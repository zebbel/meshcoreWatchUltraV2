#pragma once
#include "AdvancedCompanion.h"
#include <cstring>
namespace meshcore::engine {
    inline uint32_t advanced_u32(const uint8_t *p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
    inline void advanced_put32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=uint8_t(v>>(i*8));}
    class SignedAdvertCache {
        struct Entry {uint8_t key[32]{}, bytes[200]{};uint16_t size=0;uint32_t stamp=0;uint64_t order=0;};
        Entry entries_[128]{};uint64_t order_=0;size_t count_=0;
    public:
        size_t count()const{return count_;}
        bool put(const uint8_t *key,uint32_t stamp,const uint8_t *bytes,size_t n){
            if(!key||!bytes||!n||n>sizeof(Entry::bytes))return false;
            Entry *slot=nullptr,*empty=nullptr,*oldest=&entries_[0];
            for(auto &e:entries_){if(e.size&&!std::memcmp(e.key,key,32)){slot=&e;break;}if(!e.size&&!empty)empty=&e;if(e.order<oldest->order)oldest=&e;}
            if(!slot)slot=empty?empty:oldest;else if(stamp<slot->stamp)return false;
            if(!slot->size)++count_;
            std::memcpy(slot->key,key,32);std::memcpy(slot->bytes,bytes,n);slot->size=uint16_t(n);slot->stamp=stamp;slot->order=++order_;return true;
        }
        size_t get(const uint8_t *key,uint8_t *out,size_t cap) const {
            if(!key||!out)return 0;
            for(const auto &e:entries_)if(e.size&&!std::memcmp(e.key,key,32)){
                if(cap<e.size)return 0;
                std::memcpy(out,e.bytes,e.size);return e.size;
            }
            return 0;
        }
    };
    struct AdvancedPending {
        uint8_t command=0,key[32]{},trace_flags=0,trace_size=0,trace_path[184]{};uint32_t session=0,tag=0,auth=0;int64_t deadline=-1;const void *packet=nullptr;
        bool active() const {return command!=0;}
        bool matches(const uint8_t *peer,uint32_t response_tag,int64_t now) const {
            return active()&&!packet&&command!=36&&now<deadline&&peer&&!std::memcmp(key,peer,32)&&(command==26||response_tag==tag);
        }
        bool trace_matches(uint32_t t,uint32_t a,int64_t now)const{return command==36&&!packet&&now<deadline&&tag==t&&auth==a;}
        void clear(){*this={};}
    };
    // Generic 0x8c includes a tag but no peer key. Never forward a mismatched
    // response that could masquerade as the phone's currently pending request.
    inline bool unsolicited_allowed(const AdvancedPending &pending,const uint8_t *peer,uint32_t tag){
        if(!peer)return false;
        if(!pending.active()||pending.command==36)return true;
        if(pending.command==26)return std::memcmp(pending.key,peer,32)!=0;
        return pending.tag!=tag;
    }
    // Mirrors upstream keepalive interval and 2.5x expiry using monotonic time.
    struct AdvancedConnection {
        uint8_t key[32]{};uint32_t interval_ms=0,ack=0;int64_t ping=-1,expires=-1;const void *packet=nullptr;
        void touch(int64_t now){ping=now+int64_t(interval_ms)*1000;expires=now+int64_t(interval_ms)*2500;ack=0;packet=nullptr;}
    };
}
