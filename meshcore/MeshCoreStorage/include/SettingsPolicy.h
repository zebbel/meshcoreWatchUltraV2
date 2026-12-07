#pragma once
#include "MeshCoreData.h"
namespace meshcore::storage {
// Target-wide safety policy. 1–100% dutycycle maps to 0–99 airtime factor.
inline constexpr uint32_t max_rx_delay_milli=20000;
inline constexpr uint32_t max_airtime_factor_milli=99000;
inline constexpr bool valid_target_policy(const NodeSettings &s){
    return !s.repeating&&s.rx_delay_milli<=max_rx_delay_milli&&s.airtime_factor_milli<=max_airtime_factor_milli&&
        s.gps_interval_seconds<=max_gps_interval_seconds;
}
// Strict unsigned decimal seconds, shared by local CLI and companion variables.
// Output is unchanged on invalid input; bounded before arithmetic.
inline bool parse_gps_interval(const char *text,size_t n,uint32_t &out){
    if(!text||n<1||n>5)return false;
    uint32_t value=0;
    for(size_t i=0;i<n;++i){
        if(text[i]<'0'||text[i]>'9')return false;
        value=value*10+uint32_t(text[i]-'0');
    }
    if(value>max_gps_interval_seconds)return false;
    out=value;return true;
}
// Local CLI duration alias. The v14 gps_interval variable and legacy setter
// remain strict decimal seconds. Reject overflow before multiplying the unit.
inline bool parse_gps_period(const char *text,size_t n,uint32_t &out){
    if(!text||n<1||n>6)return false;
    uint32_t unit=1;
    switch(text[n-1]){
        case 's':--n;break;
        case 'm':unit=60;--n;break;
        case 'h':unit=3600;--n;break;
        case 'd':unit=86400;--n;break;
        default:break;
    }
    uint32_t value=0;
    if(!parse_gps_interval(text,n,value)||value>max_gps_interval_seconds/unit)return false;
    out=value*unit;return true;
}
inline constexpr bool same_radio(const RadioConfig &a,const RadioConfig &b){
    return a.frequency_hz==b.frequency_hz&&a.bandwidth_hz==b.bandwidth_hz&&
        a.spreading_factor==b.spreading_factor&&a.coding_rate==b.coding_rate&&a.tx_power_dbm==b.tx_power_dbm;
}
}
