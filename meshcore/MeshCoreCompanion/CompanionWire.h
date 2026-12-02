#pragma once
#include "CompanionProtocol.h"
#include "MessageSyncFrame.h"
#include "CompanionDataFrames.h"
#include "CryptoSupport.h"
#include "NativeCli.h"
#include "ProtocolInfo.h"
#include "TelemetryFrames.h"
#include "esp_heap_caps.h"
#include <cstdlib>
#include "esp_log.h"
#include <cstring>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace meshcore::companion::wire {
        inline constexpr int64_t response_timeout_us=5000000;
        inline constexpr size_t budget=4;
        static_assert(storage_config::max_contacts%2==0 && storage_config::max_contacts<=510);
        static_assert(storage_config::max_channels<=255);
        static_assert(sizeof(BleTransportAdapter::Frame::data)>=148);
        enum Error : uint8_t { unsupported=1, not_found=2, table_full=3, bad_state=4, io_error=5, illegal_arg=6 };
        inline CompanionPosition selected_position(const NodeSettings &s,const CompanionPlatform &p){
            // Configured manual coordinates are available to the authenticated
            // local app even when advert sharing is disabled. Never use a stale GPS fix.
            if(s.gps_source&&s.share_position&&p.position)return p.position();
            return {s.manual_position_valid,false,s.latitude_e6,s.longitude_e6,0};
        }
        inline void put32(uint8_t *p,uint32_t v){ for(unsigned i=0;i<4;++i) p[i]=uint8_t(v>>(8*i)); }
        inline uint32_t get32(const uint8_t *p){ return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24); }
        inline int32_t get_i32(const uint8_t *p){const auto v=get32(p);int32_t out;std::memcpy(&out,&v,4);return out;}
        inline void fixed_text(uint8_t *p,size_t n,const char *s){std::memset(p,0,n);std::memcpy(p,s,std::min(n-1,std::strlen(s)));}
        inline bool lookup(storage::Store &store,const uint8_t *key,ContactRecord &out){
            const auto count=store.status().contact_count;
            for(size_t i=0;i<count;++i) if(store.contact_at(i,out)&&std::memcmp(out.public_key,key,32)==0)return true;
            return false;
        }
}
