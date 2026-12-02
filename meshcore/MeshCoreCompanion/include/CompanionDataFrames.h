#pragma once
#include "CompanionData.h"
#include "RadioConfig.h"
#include <algorithm>
#include <cmath>
namespace meshcore::companion {
    // Exact pinned response 24 layouts; no invented RF noise measurements.
    inline size_t encode_stats(uint8_t kind,const CompanionDataStats &m,const RadioStatus &r,uint16_t battery,uint32_t uptime,uint8_t *o,size_t cap){
        const size_t n=kind==0?11:kind==1?14:kind==2?30:0;
        if(!o||!n||cap<n)return 0;
        auto put16=[](uint8_t *p,uint16_t v){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);};
        auto put32=[](uint8_t *p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=uint8_t(v>>(i*8));};
        auto signal=[](float v){return std::isfinite(v)?uint8_t(int8_t(std::max(-128.f,std::min(127.f,v)))):uint8_t(0);};
        auto secs=[](uint64_t ms){return uint32_t(std::min<uint64_t>(ms/1000,UINT32_MAX));};
        o[0]=24;o[1]=kind;
        if(kind==0){put16(o+2,battery);put32(o+4,uptime);put16(o+8,m.error_flags);o[10]=m.outbound;}
        else if(kind==1){put16(o+2,0);o[4]=r.signal_valid?signal(r.last_rssi_dbm):0;o[5]=r.signal_valid?signal(r.last_snr_db*4):0;
            put32(o+6,secs(r.tx_airtime_ms));put32(o+10,secs(r.rx_airtime_ms));}
        else {put32(o+2,r.packets_received);put32(o+6,r.packets_transmitted);put32(o+10,m.sent_flood);put32(o+14,m.sent_direct);
            put32(o+18,m.recv_flood);put32(o+22,m.recv_direct);put32(o+26,r.receive_errors);}
        return n;
    }
}
