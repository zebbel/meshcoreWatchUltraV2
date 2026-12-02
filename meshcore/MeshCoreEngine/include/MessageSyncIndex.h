#pragma once
#include "MeshCoreMessage.h"
#include "MeshCoreStorageConfig.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>

namespace meshcore::engine {
    // Owner-only routing metadata cache in PSRAM, no message copies or secrets.
    class MessageSyncIndex {
        using Key=std::array<uint8_t,32>;
        Key contacts_[storage_config::max_contacts]{};
        Key channels_[storage_config::max_channels]{};
        bool used_[storage_config::max_channels]{};
        size_t contacts_count_=0;
    public:
        void clear_contacts(){contacts_count_=0;}
        bool add_contact(const uint8_t key[32]){
            if(contacts_count_==storage_config::max_contacts)return false;
            std::memcpy(contacts_[contacts_count_++].data(),key,32);return true;
        }
        void sort_contacts(){std::sort(contacts_,contacts_+contacts_count_);}
        void clear_channels(){std::fill(std::begin(used_),std::end(used_),false);}
        void set_channel(size_t i,const uint8_t key[32]){
            if(i<storage_config::max_channels){std::memcpy(channels_[i].data(),key,32);used_[i]=true;}
        }
        bool resolve_channel(const uint8_t *key,uint8_t &slot) const {
            slot=0xff;for(size_t i=0;i<storage_config::max_channels;++i){
                if(used_[i] && !std::memcmp(channels_[i].data(),key,32)){slot=uint8_t(i);return true;}
            }
            return false;
        }
        bool resolve(const MessageInfo &r,uint8_t &slot) const {
            slot=0xff;
            if(r.kind==MessageKind::channel){
                return resolve_channel(r.conversation,slot);
            }
            if(r.kind!=MessageKind::direct && r.kind!=MessageKind::signed_direct)return false;
            return resolve_peer(r.conversation);
        }
        bool resolve_peer(const uint8_t *key) const {
            // Six-byte wire prefix must uniquely identify the original full key.
            const auto *end=contacts_+contacts_count_;
            const auto *first=std::lower_bound(contacts_,end,key,
                [](const Key &a,const uint8_t *b){return std::memcmp(a.data(),b,6)<0;});
            return first!=end && !std::memcmp(first->data(),key,32) &&
                (first+1==end || std::memcmp((first+1)->data(),key,6)!=0);
        }
    };
}
