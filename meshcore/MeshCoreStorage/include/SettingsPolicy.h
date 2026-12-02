#pragma once
#include "MeshCoreData.h"
namespace meshcore::storage {
// Target-wide safety policy. 1–100% dutycycle maps to 0–99 airtime factor.
inline constexpr uint32_t max_rx_delay_milli=20000;
inline constexpr uint32_t max_airtime_factor_milli=99000;
inline constexpr bool valid_target_policy(const NodeSettings &s){
    return !s.repeating&&s.rx_delay_milli<=max_rx_delay_milli&&s.airtime_factor_milli<=max_airtime_factor_milli;
}
inline constexpr bool same_radio(const RadioConfig &a,const RadioConfig &b){
    return a.frequency_hz==b.frequency_hz&&a.bandwidth_hz==b.bandwidth_hz&&
        a.spreading_factor==b.spreading_factor&&a.coding_rate==b.coding_rate&&a.tx_power_dbm==b.tx_power_dbm;
}
}
