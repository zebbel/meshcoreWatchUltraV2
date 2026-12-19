#pragma once
#include "CompanionProtocol.h"
#include "NativeWire.h"
#include <cstring>

namespace meshcore::companion::wire {
        inline constexpr int64_t response_timeout_us=5000000;
        inline constexpr size_t budget=4;
        static_assert(storage_config::max_contacts%2==0 && storage_config::max_contacts<=510);
        static_assert(storage_config::max_channels<=255);
        static_assert(sizeof(BleTransportAdapter::Frame::data)>=148);
        enum Error : uint8_t { unsupported=1, not_found=2, table_full=3, bad_state=4, io_error=5, illegal_arg=6 };
        inline CompanionPosition selected_position(const NodeSettings &s,const CompanionPlatform &p){
            // Authenticated APP_START reports the selected position source
            // independently of RF advert sharing. Never fall back between sources.
            if(!s.gps_source)return select_position(s,p,true);
            if(!p.local_gps_position)return {};
            const auto fix=p.local_gps_position(s);
            if(!fix.valid||fix.latitude_e6<-90000000||fix.latitude_e6>90000000||
               fix.longitude_e6<-180000000||fix.longitude_e6>180000000)return {};
            return fix;
        }
        using native_wire::put32;
        using native_wire::get32;
        using native_wire::get_i32;
        using native_wire::fixed_text;
        inline bool lookup(storage::Store &store,const uint8_t *key,ContactRecord &out){
            const auto count=store.status().contact_count;
            for(size_t i=0;i<count;++i) if(store.contact_at(i,out)&&std::memcmp(out.public_key,key,32)==0)return true;
            return false;
        }
}
