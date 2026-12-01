#include "MeshCoreEngine.h"
#include "CryptoSupport.h"
#include <SHA256.h>
#include "esp_timer.h"
#include "esp_log.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace meshcore::engine {
    namespace {
        constexpr char tag[]="MeshEngine";
        constexpr int64_t pending_service_us=20000;
        constexpr size_t receive_budget=4;
        static_assert(MAX_CONTACTS==storage_config::max_contacts);
        static_assert(MAX_GROUP_CHANNELS==storage_config::max_channels);
        constexpr size_t advert_prefix=PUB_KEY_SIZE+4+SIGNATURE_SIZE;
        bool valid_envelope(const uint8_t *raw,int len){
            if(!raw || len<2 || len>MAX_TRANS_UNIT)return false;
            const uint8_t route=raw[0]&PH_ROUTE_MASK;
            const int path_offset=(route==ROUTE_TYPE_TRANSPORT_FLOOD || route==ROUTE_TYPE_TRANSPORT_DIRECT)?5:1;
            if(len<=path_offset || (raw[0]>>PH_VER_SHIFT)>PAYLOAD_VER_1)return false;
            const uint8_t path=raw[path_offset];
            if(!mesh::Packet::isValidPathLen(path))return false;
            const int path_bytes=(path&63)*((path>>6)+1);
            const int payload_bytes=len-path_offset-1-path_bytes;
            return payload_bytes>0 && payload_bytes<=MAX_PACKET_PAYLOAD;
        }
        void apply_contact(ContactInfo &out,const ContactRecord &in){
            std::memcpy(out.id.pub_key,in.public_key,32);std::memcpy(out.name,in.name,32);
            out.type=in.type;out.flags=in.flags;out.out_path_len=in.out_path_len;
            std::memcpy(out.out_path,in.out_path,64);out.last_advert_timestamp=in.last_advert_timestamp;
            out.lastmod=in.lastmod;out.gps_lat=in.gps_lat;out.gps_lon=in.gps_lon;out.sync_since=in.sync_since;
        }
        ContactRecord value_contact(const ContactInfo &in){
            ContactRecord out{};
            std::memcpy(out.public_key,in.id.pub_key,32);std::memcpy(out.name,in.name,32);
            out.type=in.type;out.flags=in.flags;out.out_path_len=in.out_path_len;
            std::memcpy(out.out_path,in.out_path,64);out.last_advert_timestamp=in.last_advert_timestamp;
            out.lastmod=in.lastmod;out.gps_lat=in.gps_lat;out.gps_lon=in.gps_lon;out.sync_since=in.sync_since;
            // BaseChatMesh string updates may leave old bytes after the NUL.
            if(auto *end=static_cast<char *>(std::memchr(out.name,0,sizeof(out.name))))
                std::memset(end,0,sizeof(out.name)-size_t(end-out.name));
            if(out.out_path_len==0xff)std::memset(out.out_path,0,sizeof(out.out_path));
            else if(mesh::Packet::isValidPathLen(out.out_path_len)){
                const size_t n=size_t((out.out_path_len>>6)+1)*(out.out_path_len&63);
                std::memset(out.out_path+n,0,sizeof(out.out_path)-n);
            }
            return out;
        }
        bool advert_data_valid(const uint8_t *data,size_t len){
            // Guard parser's optional-field reads before calling unchanged upstream.
            if(!data || !len || len>MAX_ADVERT_DATA_SIZE)return false;
            const uint8_t flags=data[0],type=flags&0x0f;
            const size_t fixed=1+((flags&ADV_LATLON_MASK)?8:0)+((flags&ADV_FEAT1_MASK)?2:0)+((flags&ADV_FEAT2_MASK)?2:0);
            if(type<ADV_TYPE_CHAT || type>ADV_TYPE_SENSOR || !(flags&ADV_NAME_MASK) || len<=fixed)return false;
            if(std::memchr(data+fixed,0,len-fixed))return false;
            AdvertDataParser parser(data,static_cast<uint8_t>(len));
            return parser.isValid() && parser.hasName() && (!parser.hasLatLon() ||
                (parser.getIntLat()>=-90000000 && parser.getIntLat()<=90000000 && parser.getIntLon()>=-180000000 && parser.getIntLon()<=180000000));
        }
        // Upstream TransportKeyStore includes Arduino filesystem APIs; this small
        // native adapter uses the same pinned HMAC operation and reserved codes.
        uint16_t scope_code(const uint8_t key[16],const mesh::Packet &packet){
            uint16_t code=0;SHA256 sha;sha.resetHMAC(key,16);
            const uint8_t type=packet.getPayloadType();sha.update(&type,1);sha.update(packet.payload,packet.payload_len);
            sha.finalizeHMAC(key,16,reinterpret_cast<uint8_t *>(&code),sizeof(code));
            return code==0?1:code==0xffff?0xfffe:code;
        }
    }
    NativeEngine::NativeEngine(RadioAdapter &radio,RandomAdapter &rng,storage::Store &store)
        :radio_(radio),rng_(rng),store_(store),radio_view_(radio,status_){status_.psram_bytes=sizeof(NativeEngine);}
    NativeEngine::~NativeEngine(){destroy_chat();}
    unsigned long NativeEngine::Millis::getMillis(){return static_cast<uint32_t>(esp_timer_get_time()/1000);}
    uint32_t NativeEngine::Clock::getCurrentTime(){
        if(use_fixed_time)return fixed_time;
        uint32_t value=0;return read && read(value)==ESP_OK?value:0;
    }
    int NativeEngine::RadioView::recvRaw(uint8_t *bytes,int size){
        const int length=radio_.recvRaw(bytes,size);
        if(length<=0)return 0;
        if(!valid_envelope(bytes,length)){++status_.malformed_rx;return 0;}
        return length;
    }
    bool NativeEngine::RadioView::startSendRaw(const uint8_t *bytes,int size){
        // Defense in depth: no non-advert transmission while messaging is disabled.
        if(!valid_envelope(bytes,size) || ((bytes[0]>>PH_TYPE_SHIFT)&0x0f)!=PAYLOAD_TYPE_ADVERT){++status_.blocked_tx;return false;}
        return radio_.startSendRaw(bytes,size); // native final CAD gate remains mandatory
    }
    float NativeEngine::RadioView::getLastSNR() const {
        const float snr=radio_.getLastSNR();
        return std::isfinite(snr)?std::max(-32.f,std::min(31.75f,snr)):0.f;
    }
    void NativeEngine::prepare(const mesh::LocalIdentity &identity,ReadUtc read,SnapshotLock lock,SnapshotLock publish_unlock){
        identity_=&identity;clock_.read=read;lock_=lock;publish_unlock_=publish_unlock;store_.bind(*this);
    }
    void NativeEngine::destroy_chat(){
        if(chat_){chat_->~Chat();chat_=nullptr;meshcore_port::crypto::wipe(chat_memory_,sizeof(chat_memory_));}
        status_.initialized=false;status_.advertisements_ready=false;next_service_us_=-1;
    }
    bool NativeEngine::reset_dataset(){
        if(!identity_ || status_.initialized || busy())return false;
        destroy_chat();
        chat_=new(chat_memory_) Chat(radio_view_,millis_,rng_,clock_,pool_,tables_,*this);
        chat_->self_id=*identity_;
        return true;
    }
    void NativeEngine::activate(){
        if(status_.initialized || !chat_ || !store_.status().loaded)return;
        chat_->begin();status_.initialized=true;status_.advertisements_ready=true;
        ESP_LOGI(tag,"Native BaseChatMesh ready (advertisements): contacts=%u channels=%u pool=%u PSRAM=%u bytes",
            unsigned(contact_count()),unsigned(store_.status().channel_count),unsigned(PacketPool::capacity),unsigned(sizeof(NativeEngine)));
    }
    size_t NativeEngine::contact_count() const {return chat_?static_cast<size_t>(chat_->getNumContacts()):0;}
    bool NativeEngine::read_contact(size_t index,ContactRecord &out) const {
        if(!chat_ || index>=contact_count())return false;
        ContactInfo native{};
        if(!chat_->getContactByIdx(static_cast<uint32_t>(index+MAX_ANON_CONTACTS),native))return false;
        out=value_contact(native);meshcore_port::crypto::wipe(&native,sizeof(native));return true;
    }
    bool NativeEngine::write_contact(const ContactRecord &value){
        if(!chat_ || !storage::Store::valid_contact(value))return false;
        auto *existing=chat_->lookupContactByPubKey(value.public_key,32);
        if(existing && existing->type!=ADV_TYPE_NONE){apply_contact(*existing,value);return true;}
        if(contact_count()>=storage_config::max_contacts)return false;
        ContactInfo native{};apply_contact(native,value);native.shared_secret_valid=false;
        const bool ok=chat_->addContact(native);meshcore_port::crypto::wipe(&native,sizeof(native));return ok;
    }
    bool NativeEngine::erase_contact(const uint8_t key[32]){
        if(!chat_ || !key)return false;
        auto *c=chat_->lookupContactByPubKey(key,32);
        if(!c || c->type==ADV_TYPE_NONE)return false;
        // Keep identity for upstream remove lookup; wipe the departing secret.
        uint8_t pub[32];std::memcpy(pub,c->id.pub_key,32);
        meshcore_port::crypto::wipe(c,sizeof(*c));std::memcpy(c->id.pub_key,pub,32);
        return chat_->removeContact(*c);
    }
    bool NativeEngine::read_channel(size_t index,ChannelConfig &out) const {
        if(!chat_ || index>=storage_config::max_channels)return false;
        ChannelDetails channel{};
        const bool ok=chat_->getChannel(static_cast<int>(index),channel) && channel.name[0];
        if(ok){out={};std::memcpy(out.name,channel.name,32);std::memcpy(out.secret,channel.channel.secret,32);
            out.key_length=16;for(size_t i=16;i<32;++i)if(out.secret[i]){out.key_length=32;break;}}
        meshcore_port::crypto::wipe(&channel,sizeof(channel));return ok;
    }
    bool NativeEngine::write_channel(size_t index,const ChannelConfig *value){
        if(!chat_ || index>=storage_config::max_channels)return false;
        ChannelDetails channel{};
        if(value){std::memcpy(channel.name,value->name,32);std::memcpy(channel.channel.secret,value->secret,32);}
        const bool ok=chat_->setChannel(static_cast<int>(index),channel);
        meshcore_port::crypto::wipe(&channel,sizeof(channel));return ok;
    }
    float NativeEngine::Chat::getAirtimeBudgetFactor() const {
        return owner_.store_.settings().airtime_factor_milli/1000.f;
    }
    bool NativeEngine::Chat::shouldAutoAddContactType(uint8_t type) const {
        if(type<ADV_TYPE_CHAT || type>ADV_TYPE_SENSOR)return false;
        return isAutoAddEnabled() || (owner_.store_.settings().autoadd_config&(1u<<type));
    }
    mesh::DispatcherAction NativeEngine::Chat::onRecvPacket(mesh::Packet *packet){
        ++owner_.status_.valid_rx;
        if(packet->getPayloadType()!=PAYLOAD_TYPE_ADVERT){
            if(getTables()->wasSeen(packet))++owner_.status_.duplicate_rx;
            else getTables()->markSeen(packet);
            return ACTION_RELEASE;
        }
        if(packet->payload_len<=advert_prefix || packet->payload_len>advert_prefix+MAX_ADVERT_DATA_SIZE ||
            !advert_data_valid(packet->payload+advert_prefix,packet->payload_len-advert_prefix)){
            ++owner_.status_.malformed_rx;return ACTION_RELEASE;
        }
        const auto before=owner_.tables_.getNumDirectDups()+owner_.tables_.getNumFloodDups();
        const auto accepted=owner_.status_.adverts_accepted;
        const auto result=mesh::Mesh::onRecvPacket(packet); // unchanged signature and replay verification
        const auto after=owner_.tables_.getNumDirectDups()+owner_.tables_.getNumFloodDups();
        if(after!=before)++owner_.status_.duplicate_rx;
        else if(accepted==owner_.status_.adverts_accepted)++owner_.status_.adverts_rejected;
        return result;
    }
    void NativeEngine::Chat::onAdvertRecv(mesh::Packet *pkt,const mesh::Identity &id,uint32_t timestamp,const uint8_t *data,size_t len){
        // Upstream calls this only after signature verification. Unknown replay
        // suppression also uses the volatile path cache; known contacts use upstream.
        AdvertPath previous{};
        if(owner_.paths_.get(id.pub_key,previous) && timestamp<=previous.advert_timestamp)return;
        // Capture UTC before entering the snapshot lock. The callback path
        // only performs bounded native DB mutations and value copies.
        owner_.clock_.fixed_time=owner_.clock_.getCurrentTime();
        owner_.clock_.use_fixed_time=true;
        if(owner_.lock_)owner_.lock_();
        BaseChatMesh::onAdvertRecv(pkt,id,timestamp,data,len);
        if(owner_.publish_unlock_)owner_.publish_unlock_();
        owner_.clock_.use_fixed_time=false;
    }
    void NativeEngine::Chat::onDiscoveredContact(ContactInfo &c,bool is_new,uint8_t len,const uint8_t *path){owner_.record_discovery(c,is_new,len,path);}
    void NativeEngine::record_discovery(ContactInfo &c,bool is_new,uint8_t len,const uint8_t *path){
        ++status_.adverts_accepted;
        auto record=value_contact(c);
        // Upstream is_new distinguishes un-stored discoveries (including hop
        // limit and full table) from saved contacts, not first-ever observation.
        if(!is_new){store_.contacts_changed(esp_timer_get_time());}
        push_discovery({is_new?DiscoveryKind::discovered:DiscoveryKind::stored,record});
        if(!mesh::Packet::isValidPathLen(len) || !path)return;
        AdvertPath p{};std::memcpy(p.public_key,c.id.pub_key,32);p.path_len=len;
        const size_t n=size_t((len>>6)+1)*(len&63);std::memcpy(p.path,path,n);
        p.received_us=esp_timer_get_time();p.received_utc=c.lastmod;p.advert_timestamp=c.last_advert_timestamp;
        p.rssi_dbm=radio_.getLastRSSI();p.snr_db=radio_view_.getLastSNR();paths_.put(p);
    }
    void NativeEngine::Chat::onContactOverwrite(const uint8_t *key){
        DiscoveryEvent e{};e.kind=DiscoveryKind::removed;std::memcpy(e.contact.public_key,key,32);owner_.push_discovery(e);
    }
    void NativeEngine::Chat::onContactsFull(){DiscoveryEvent e{};e.kind=DiscoveryKind::full;owner_.push_discovery(e);}
    void NativeEngine::push_discovery(const DiscoveryEvent &e){
        if(discovery_size_==discovery_capacity){++status_.discovery_dropped;return;}
        discoveries_[(discovery_head_+discovery_size_)%discovery_capacity]=e;++discovery_size_;
    }
    bool NativeEngine::pop_discovery(DiscoveryEvent &out){
        if(!discovery_size_)return false;
        out=discoveries_[discovery_head_];discoveries_[discovery_head_]={};
        discovery_head_=(discovery_head_+1)%discovery_capacity;--discovery_size_;return true;
    }
    void NativeEngine::discard_discovery(){status_.discovery_dropped+=static_cast<uint32_t>(discovery_size_);discovery_size_=0;discovery_head_=0;}
    void NativeEngine::Chat::logTx(mesh::Packet *p,int){if(p->getPayloadType()==PAYLOAD_TYPE_ADVERT)++owner_.status_.adverts_sent;}
    void NativeEngine::Chat::logTxFail(mesh::Packet *p,int){if(p->getPayloadType()==PAYLOAD_TYPE_ADVERT)++owner_.status_.adverts_failed;}
    esp_err_t NativeEngine::advertise(bool flood,bool position_valid,int32_t lat,int32_t lon){
        if(!status_.advertisements_ready || !radio_.status().available)return ESP_ERR_INVALID_STATE;
        uint32_t utc=0;if(!clock_.read || clock_.read(utc)!=ESP_OK || !utc)return ESP_ERR_INVALID_STATE;
        // No duplicate timestamp after rapid repeat or RTC rollback; require a
        // real newer UTC rather than inventing time or future-dating packets.
        if(utc<=last_advert_time_)return ESP_ERR_INVALID_STATE;
        const auto &s=store_.settings();
        if(s.share_position && position_valid && (lat<-90000000 || lat>90000000 || lon<-180000000 || lon>180000000))return ESP_ERR_INVALID_ARG;
        // Upstream retry arithmetic uses signed 32-bit millisecond delays.
        // Reject extreme stored tuning only when it would exceed that range;
        // never increase the user's configured duty cycle to make it fit.
        const uint64_t max_delay=uint64_t(radio_.getEstAirtimeFor(MAX_TRANS_UNIT))*(1000ULL+s.airtime_factor_milli)/1000ULL;
        if(max_delay>=INT32_MAX)return ESP_ERR_INVALID_ARG;
        clock_.fixed_time=utc;clock_.use_fixed_time=true;
        auto *pkt=s.share_position && position_valid?chat_->createSelfAdvert(s.node_name,lat/1e6,lon/1e6):chat_->createSelfAdvert(s.node_name);
        clock_.use_fixed_time=false;
        if(!pkt)return ESP_ERR_NO_MEM;
        if(flood){
            const auto &scope=store_.scope();bool scoped=false;for(auto b:scope.key)if(b){scoped=true;break;}
            if(scoped){uint16_t codes[2]={scope_code(scope.key,*pkt),0};chat_->sendFlood(pkt,codes,0,s.path_hash_mode+1);}
            else chat_->sendFlood(pkt,uint32_t(0),s.path_hash_mode+1);
        }else chat_->sendZeroHop(pkt);
        last_advert_time_=utc;++status_.adverts_queued;next_service_us_=esp_timer_get_time();return ESP_OK;
    }
    void NativeEngine::service(int64_t now_us){
        if(!status_.initialized || !chat_){next_service_us_=-1;return;}
        if(!radio_.status().available && !busy()){next_service_us_=-1;return;}
        // Dispatcher alone owns held TX until real completion or its timeout.
        // A held packet is pending even after it has left the outbound queue.
        for(size_t i=0;i<receive_budget;++i){
            chat_->loop();if(!radio_.isInRecvMode() || !radio_.irq_pending())break;
        }
        next_service_us_=busy()?std::max(now_us,esp_timer_get_time())+pending_service_us:-1;
    }
    EngineStatus NativeEngine::status() const {
        auto copy=status_;const auto dataset=store_.status();
        copy.contact_count=contact_count();copy.channel_count=dataset.channel_count;
        copy.dataset_revision=dataset.contact_revision+dataset.channel_revision;
        copy.advert_paths=paths_.size();copy.pool_capacity=PacketPool::capacity;
        copy.pool_free=static_cast<size_t>(pool_.getFreeCount());copy.pool_high_water=pool_.high_water();
        copy.pool_exhaustions=pool_.exhaustions();copy.pool_invalid_operations=pool_.invalid_operations();return copy;
    }
}
