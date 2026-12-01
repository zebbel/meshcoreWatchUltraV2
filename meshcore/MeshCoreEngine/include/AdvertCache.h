#pragma once
#include "MeshCoreDiscovery.h"
#include <cstring>
namespace meshcore::engine {
    // Owner-only, fixed PSRAM allocation as part of NativeEngine.
    class AdvertCache {
    public:
        static constexpr size_t capacity=128;
        bool get(const uint8_t key[32],AdvertPath &out) const {
            for(const auto &slot:slots_) if(slot.used && std::memcmp(slot.value.public_key,key,32)==0){out=slot.value;return true;}
            return false;
        }
        void put(const AdvertPath &value){
            Slot *target=nullptr,*empty=nullptr,*oldest=nullptr;
            for(auto &slot:slots_){
                if(slot.used && std::memcmp(slot.value.public_key,value.public_key,32)==0){target=&slot;break;}
                if(!slot.used && !empty)empty=&slot;
                if(slot.used && (!oldest || slot.value.received_us<oldest->value.received_us))oldest=&slot;
            }
            if(!target)target=empty?empty:oldest;
            if(!target)return;
            if(!target->used)++count_;
            target->used=true;target->value=value;
        }
        size_t size() const {return count_;}
    private:
        struct Slot {bool used=false;AdvertPath value{};};
        Slot slots_[capacity]{};
        size_t count_=0;
    };
}
