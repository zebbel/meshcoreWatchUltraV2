#include "MeshCoreEngine.h"
#include "CryptoSupport.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace meshcore::engine {
    namespace {
        constexpr char tag[] = "MeshEngine";
        constexpr int64_t pending_service_us = 20000; // Option A; only when there is pending work
        constexpr size_t receive_budget = 4;
        static_assert(MAX_CONTACTS == storage_config::max_contacts);
        static_assert(MAX_GROUP_CHANNELS == storage_config::max_channels);
        // Upstream tryParsePacket reads the header/path fields before checking
        // length. Validate the entire envelope first, including transport codes.
        bool valid_envelope(const uint8_t *raw, int len){
            if(!raw || len < 2 || len > MAX_TRANS_UNIT) return false;
            const uint8_t route = raw[0] & PH_ROUTE_MASK;
            const int path_offset = (route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT) ? 5 : 1;
            if(len <= path_offset || (raw[0] >> PH_VER_SHIFT) > PAYLOAD_VER_1) return false;
            const uint8_t path = raw[path_offset];
            if(!mesh::Packet::isValidPathLen(path)) return false;
            const int path_bytes = (path & 63) * ((path >> 6) + 1);
            const int payload_bytes = len - path_offset - 1 - path_bytes;
            return payload_bytes > 0 && payload_bytes <= MAX_PACKET_PAYLOAD;
        }
        ContactInfo native_contact(const ContactRecord &record){
            ContactInfo result{};
            std::memcpy(result.id.pub_key, record.public_key, PUB_KEY_SIZE);
            std::memcpy(result.name, record.name, sizeof(result.name));
            result.type = record.type; result.flags = record.flags;
            result.out_path_len = record.out_path_len;
            std::memcpy(result.out_path, record.out_path, sizeof(result.out_path));
            result.last_advert_timestamp = record.last_advert_timestamp;
            result.lastmod = record.lastmod;
            result.gps_lat = record.gps_lat; result.gps_lon = record.gps_lon;
            result.sync_since = record.sync_since;
            result.shared_secret_valid = false;
            return result;
        }
    }
    NativeEngine::NativeEngine(RadioAdapter &radio, RandomAdapter &rng, storage::Store &store)
        : radio_(radio), rng_(rng), store_(store), radio_view_(radio, status_) {
        status_.psram_bytes = sizeof(NativeEngine);
    }
    NativeEngine::~NativeEngine(){ destroy_chat(); }
    unsigned long NativeEngine::Millis::getMillis(){
        // Upstream time comparisons use a wrapping 32-bit millisecond clock.
        return static_cast<uint32_t>(esp_timer_get_time() / 1000);
    }
    uint32_t NativeEngine::Clock::getCurrentTime(){
        uint32_t value = 0;
        return read && read(value) == ESP_OK ? value : 0;
    }
    int NativeEngine::RadioView::recvRaw(uint8_t *bytes, int size){
        const int length = radio_.recvRaw(bytes, size);
        if(length <= 0) return 0;
        if(!valid_envelope(bytes, length)){ ++status_.malformed_rx; return 0; }
        return length;
    }
    float NativeEngine::RadioView::getLastSNR() const {
        const float snr = radio_.getLastSNR();
        // Dispatcher stores SNR as an int8_t in quarter-dB units.
        return std::isfinite(snr) ? std::max(-32.0f, std::min(31.75f, snr)) : 0.0f;
    }
    mesh::DispatcherAction NativeEngine::Chat::onRecvPacket(mesh::Packet *packet){
        ++status_.valid_rx;
        if(getTables()->wasSeen(packet)) ++status_.duplicate_rx;
        else getTables()->markSeen(packet);
        // Do not call Mesh::onRecvPacket until application callbacks, ACK and
        // forwarding policy have been implemented and verified. This is a
        // passive packet parser only; no acknowledgement of discarded messages.
        return ACTION_RELEASE;
    }
    void NativeEngine::destroy_chat(){
        if(chat_){
            chat_->~Chat();
            chat_ = nullptr;
            // BaseChatMesh contains the private identity and cached secrets.
            meshcore_port::crypto::wipe(chat_memory_, sizeof(chat_memory_));
        }
        status_.initialized = false;
        next_service_us_ = -1;
    }
    esp_err_t NativeEngine::project_dataset(const mesh::LocalIdentity &identity){
        // No queued/held packets can exist in the passive stage at rebuild time.
        // Do not discard packets silently if a future integration violates this.
        if(pool_.getFreeCount() != static_cast<int>(PacketPool::capacity)) return ESP_ERR_INVALID_STATE;
        destroy_chat();
        status_.contact_count = 0; status_.channel_count = 0;
        chat_ = new(chat_memory_) Chat(radio_view_, millis_, rng_, clock_, pool_, tables_, store_, status_);
        chat_->self_id = identity;
        const auto snapshot = store_.status();
        for(size_t i = 0; i < snapshot.contact_count; ++i){
            ContactRecord record{};
            if(!store_.contact_at(i, record)) return ESP_ERR_INVALID_STATE;
            auto native = native_contact(record);
            if(!chat_->addContact(native)) return ESP_ERR_NO_MEM;
            ++status_.contact_count;
        }
        for(size_t i = 0; i < storage_config::max_channels; ++i){
            ChannelConfig config{};
            if(!store_.channel_at(i, config)) continue;
            ChannelDetails channel{};
            std::memcpy(channel.name, config.name, sizeof(channel.name));
            std::memcpy(channel.channel.secret, config.secret, sizeof(channel.channel.secret));
            // Upstream setChannel computes the channel hash from the key. Store
            // already validates the 128/256-bit representation used upstream.
            const bool ok = chat_->setChannel(static_cast<int>(i), channel);
            meshcore_port::crypto::wipe(&config, sizeof(config));
            meshcore_port::crypto::wipe(&channel, sizeof(channel));
            if(!ok) return ESP_ERR_INVALID_STATE;
            ++status_.channel_count;
        }
        if(static_cast<size_t>(chat_->getNumContacts()) != snapshot.contact_count ||
            status_.channel_count != snapshot.channel_count) return ESP_ERR_INVALID_STATE;
        chat_->begin();
        status_.initialized = true;
        return ESP_OK;
    }
    void NativeEngine::refresh(const mesh::LocalIdentity &identity, ReadUtc read_utc){
        clock_.read = read_utc;
        const auto snapshot = store_.status();
        if(!snapshot.loaded) return;
        if(attempted_ && contact_revision_ == snapshot.contact_revision && channel_revision_ == snapshot.channel_revision) return;
        // If a future stage queues packets, defer a rebuild until ownership is clear.
        if(pool_.getFreeCount() != static_cast<int>(PacketPool::capacity)) return;
        attempted_ = true;
        contact_revision_ = snapshot.contact_revision; channel_revision_ = snapshot.channel_revision;
        ++status_.dataset_revision;
        status_.last_error = project_dataset(identity);
        if(status_.last_error != ESP_OK){
            destroy_chat(); status_.contact_count = 0; status_.channel_count = 0;
            ESP_LOGE(tag,"Passive engine projection failed: %s; raw RX retained", esp_err_to_name(status_.last_error));
        }else{
            ESP_LOGI(tag,"Native BaseChatMesh ready (passive): contacts=%u channels=%u pool=%u PSRAM=%u bytes",
                unsigned(status_.contact_count), unsigned(status_.channel_count), unsigned(PacketPool::capacity), unsigned(sizeof(NativeEngine)));
        }
    }
    void NativeEngine::service(int64_t now_us){
        if(!status_.initialized || !chat_ || !radio_.isInRecvMode()){ next_service_us_ = -1; return; }
        // On owner notification, service upstream once; drain at most four RXs.
        // The driver exposes no actual noise-floor/AGC maintenance. There is no
        // permanent idle polling, and no outbound work in this passive milestone.
        for(size_t i = 0; i < receive_budget; ++i){
            chat_->loop();
            if(!radio_.isInRecvMode() || !radio_.irq_pending()) break;
        }
        const bool pending = pool_.getOutboundTotal() != 0 || pool_.inbound_count() != 0;
        next_service_us_ = pending ? std::max(now_us, esp_timer_get_time()) + pending_service_us : -1;
    }
    EngineStatus NativeEngine::status() const {
        auto copy = status_;
        copy.pool_capacity = PacketPool::capacity;
        copy.pool_free = static_cast<size_t>(pool_.getFreeCount());
        copy.pool_high_water = pool_.high_water();
        copy.pool_exhaustions = pool_.exhaustions();
        copy.pool_invalid_operations = pool_.invalid_operations();
        return copy;
    }
}
