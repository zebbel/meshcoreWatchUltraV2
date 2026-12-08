#include "EngineInternal.h"
#include <new>
#include "esp_log.h"
namespace meshcore::engine {
    using namespace internal;
    NativeEngine::NativeEngine(RadioAdapter &radio,RandomAdapter &rng,storage::Store &store)
        :radio_(radio),rng_(rng),store_(store),radio_view_(radio,status_,data_push_){status_.psram_bytes=sizeof(NativeEngine);}
    NativeEngine::~NativeEngine(){destroy_chat();meshcore_port::crypto::wipe(channel_id_key_,sizeof(channel_id_key_));}
    unsigned long NativeEngine::Millis::getMillis(){return static_cast<uint32_t>(esp_timer_get_time()/1000);}
    uint32_t NativeEngine::Clock::getCurrentTime(){
        if(use_fixed_time)return fixed_time;
        uint32_t value=0;return read && read(value)==ESP_OK?value:0;
    }
    void NativeEngine::prepare(const mesh::LocalIdentity &identity,ReadUtc read,SnapshotLock lock,SnapshotLock publish_unlock){
        identity_=&identity;clock_.read=read;lock_=lock;publish_unlock_=publish_unlock;store_.bind(*this);
    }
    void NativeEngine::destroy_chat(){
        if(chat_){chat_->~Chat();chat_=nullptr;meshcore_port::crypto::wipe(chat_memory_,sizeof(chat_memory_));}
        status_.initialized=false;status_.advertisements_ready=false;status_.messaging_ready=false;next_service_us_=-1;
        sync_contacts_valid_=sync_channels_valid_=sync_selection_valid_=false;
        advanced_.clear();transient_.forget();advanced_result_={};for(auto &c:connections_)c={};
        scope_selection_.session(false,0);data_push_.session(false,0);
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
        if(!channel_id_key_ready_){rng_.random(channel_id_key_,sizeof(channel_id_key_));channel_id_key_ready_=true;}
        if(lock_)lock_();
        inbox_.set_retention(store_.settings().message_retention_seconds);
        if(publish_unlock_)publish_unlock_();
        chat_->begin();status_.initialized=true;status_.advertisements_ready=true;status_.messaging_ready=true;
        ESP_LOGI(tag,"Native BaseChatMesh ready (advertisements and messaging): contacts=%u channels=%u pool=%u PSRAM=%u bytes",
            unsigned(contact_count()),unsigned(store_.status().channel_count),unsigned(PacketPool::capacity),unsigned(sizeof(NativeEngine)));
    }
    float NativeEngine::Chat::getAirtimeBudgetFactor() const {
        return owner_.store_.settings().airtime_factor_milli/1000.f;
    }
    bool NativeEngine::safe_tuning(){
        const uint64_t max_delay=uint64_t(radio_.getEstAirtimeFor(MAX_TRANS_UNIT))*(1000ULL+store_.settings().airtime_factor_milli)/1000ULL;
        return max_delay<INT32_MAX;
    }
    void NativeEngine::service(int64_t now_us){
        if(!status_.initialized || !chat_){next_service_us_=-1;return;}
        expire_messages(now_us);service_advanced(now_us);reap_transient();
        if(!radio_.status().available && !busy()){next_service_us_=tracker_.deadline();return;}
        // Dispatcher alone owns held TX until real completion or its timeout.
        // A held packet is pending even after it has left the outbound queue.
        for(size_t i=0;i<receive_budget;++i){
            chat_->loop();if(!radio_.isInRecvMode() || !radio_.irq_pending())break;
        }
        reap_transient();
        const int64_t now=std::max(now_us,esp_timer_get_time());
        expire_messages(now);
        next_service_us_=tracker_.deadline();
        if(busy() && (next_service_us_<0 || next_service_us_>now+pending_service_us))next_service_us_=now+pending_service_us;
    }
    EngineStatus NativeEngine::status() const {
        auto copy=status_;const auto dataset=store_.status();
        copy.contact_count=contact_count();copy.channel_count=dataset.channel_count;
        copy.dataset_revision=dataset.contact_revision+dataset.channel_revision;
        copy.advert_paths=paths_.size();copy.pool_capacity=PacketPool::capacity;
        copy.pool_free=static_cast<size_t>(pool_.getFreeCount());copy.pool_high_water=pool_.high_water();
        copy.pool_exhaustions=pool_.exhaustions();copy.pool_invalid_operations=pool_.invalid_operations();
        copy.inbox_count=inbox_.size();copy.inbox_capacity=MessageInbox::capacity;copy.inbox_evictions=inbox_.evictions();
        copy.inbox_unsynced_evictions=inbox_.unsynced_evictions();copy.confirmation_dropped=tracker_.confirmation_dropped();
        copy.signed_adverts=signed_adverts_.count();copy.advanced_pending=advanced_.active();
        if(chat_){copy.tx_flood_completed=chat_->getNumSentFlood();copy.tx_direct_completed=chat_->getNumSentDirect();}
        copy.cli_pending=cli_.size();copy.cli_evictions=cli_.evictions();copy.anonymous_peer_active=transient_.active();
        copy.binary_pending=binary_.size();
        copy.binary_evictions=binary_.evictions();
        copy.data_push_pending=data_push_.size();
        copy.data_push_dropped=data_push_.dropped();
        for(const auto &c:connections_)if(c.interval_ms)++copy.active_connections;
        return copy;
    }
}
