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
inline constexpr bool same_radio(const RadioConfig &a,const RadioConfig &b){
    return a.frequency_hz==b.frequency_hz&&a.bandwidth_hz==b.bandwidth_hz&&
        a.spreading_factor==b.spreading_factor&&a.coding_rate==b.coding_rate&&a.tx_power_dbm==b.tx_power_dbm;
}
}
