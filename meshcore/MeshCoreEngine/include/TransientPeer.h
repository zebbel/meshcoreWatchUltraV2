#pragma once
#include "CryptoSupport.h"
#include "AdvancedState.h"
#include <helpers/BaseChatMesh.h>
#include <cstring>
namespace meshcore::engine {
    inline bool nonzero_peer_key(const uint8_t *key){if(!key)return false;uint8_t bits=0;for(size_t i=0;i<32;++i)bits|=key[i];return bits!=0;}
    // One outstanding anonymous request. Reuse BaseChatMesh reserved slots;
    // never call removeContact for a reserved slot (it shifts the array).
    class TransientPeer {
    public:
        bool active()const{return active_;}
        bool matches(const uint8_t *key)const{return active_&&key&&!std::memcmp(key_,key,32);}
        ContactInfo *allocate(BaseChatMesh &chat,const uint8_t *key,uint32_t stamp){
            if(active_||!stamp||!nonzero_peer_key(key)||chat.self_id.matches(key)||chat.lookupContactByPubKey(key,32))return nullptr;
            if(!insert(chat,key,stamp))return nullptr;
            std::memcpy(key_,key,32);active_=true;return chat.lookupContactByPubKey(key_,32);
        }
        bool response_allowed(const AdvancedPending &pending,const uint8_t *key,uint32_t tag,int64_t now)const{
            return matches(key)&&pending.command==57&&pending.matches(key,tag,now);
        }
        // Upstream clears a transient slot before evaluating signed-advert
        // auto-add policy. If no permanent contact was added, keep the active
        // request decryptable until its original deadline; do not save a peer.
        bool restore_if_missing(BaseChatMesh &chat,uint32_t stamp){
            if(!active_)return true;
            if(chat.lookupContactByPubKey(key_,32))return true;
            return stamp&&insert(chat,key_,stamp);
        }
        void clear(BaseChatMesh &chat){
            if(active_){if(auto *c=chat.lookupContactByPubKey(key_,32)){
                if(c->type==ADV_TYPE_NONE)meshcore_port::crypto::wipe(c,sizeof(*c));
            }}
            forget();
        }
        void forget(){meshcore_port::crypto::wipe(key_,sizeof(key_));active_=false;}
    private:
        static bool insert(BaseChatMesh &chat,const uint8_t *key,uint32_t stamp){
            ContactInfo c{};std::memcpy(c.id.pub_key,key,32);c.type=ADV_TYPE_NONE;c.out_path_len=0;c.lastmod=stamp;
            const bool ok=chat.addContact(c);meshcore_port::crypto::wipe(&c,sizeof(c));return ok;
        }
        uint8_t key_[32]{};bool active_=false;
    };
}
