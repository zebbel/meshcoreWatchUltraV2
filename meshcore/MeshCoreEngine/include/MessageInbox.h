#pragma once
#include "MeshCoreMessage.h"
#include <cstring>

namespace meshcore::engine {
    // Constructed in the owner's explicit PSRAM Runtime. No allocations or
    // failure path for a validated incoming message. Stable IDs are never slot
    // indices. Eviction is globally oldest insertion, including unsynchronized.
    class MessageInbox {
    public:
        static constexpr size_t capacity=1000;
        MessageRecord *find(uint64_t id){
            if(!id)return nullptr;
            for(size_t i=0;i<count_;++i){auto &r=records_[(head_+i)%capacity];if(r.id==id)return &r;}
            return nullptr;
        }
        MessageRecord *equivalent(const MessageRecord &value){
            // Retry attempt and receive path are deliberately not identity.
            for(size_t i=0;i<count_;++i){
                auto &r=records_[(head_+i)%capacity];
                if(r.kind==value.kind && r.outgoing==value.outgoing && r.sender_timestamp==value.sender_timestamp &&
                    std::memcmp(r.conversation,value.conversation,sizeof(r.conversation))==0 &&
                    std::memcmp(r.signed_sender_prefix,value.signed_sender_prefix,sizeof(r.signed_sender_prefix))==0 &&
                    std::strcmp(r.text,value.text)==0)return &r;
            }
            return nullptr;
        }
        MessageRecord &retain(const MessageRecord &value,bool &inserted){
            if(auto *existing=equivalent(value)){inserted=false;return *existing;}
            inserted=true;
            if(count_==capacity){
                if(!records_[head_].companion_synced)++unsynced_evictions_;
                ++evictions_;head_=(head_+1)%capacity;--count_;
            }
            auto &r=records_[(head_+count_)%capacity];r=value;r.id=++next_id_;
            ++count_;return r;
        }
        size_t size() const {return count_;}
        uint32_t evictions() const {return evictions_;}
        uint32_t unsynced_evictions() const {return unsynced_evictions_;}
    private:
        MessageRecord records_[capacity]{};
        size_t head_=0,count_=0;
        uint64_t next_id_=0;
        uint32_t evictions_=0,unsynced_evictions_=0;
    };
}
