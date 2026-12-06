#pragma once
#include <stdint.h>

namespace hardware::bluetooth::detail {
    // Accepted peripheral interval policy (60–90 ms).
    constexpr uint16_t target_min=48, target_max=72; // 60–90 ms
    struct ConnectionParameters {
        uint16_t interval=0, latency=0, supervision=0;
    };
    constexpr bool valid_parameters(ConnectionParameters p){
        // Controller permits sub-spec minimum intervals (3 units) in the
        // current SDK config. Never extrapolate from missing descriptors.
        return p.interval>=3 && p.interval<=3200 && p.latency<=499 &&
               p.supervision>=10 && p.supervision<=3200 &&
               uint32_t(p.supervision)*4U > uint32_t(p.interval)*(uint32_t(p.latency)+1U);
    }
    constexpr bool eligible(ConnectionParameters p){
        // Preserve latency and supervision; never shorten an existing interval
        // or remove existing peripheral latency. New max must satisfy timeout.
        return valid_parameters(p) && p.interval<target_min && p.latency==0 &&
               uint32_t(p.supervision)*4U>target_max;
    }
    class ConnectionTiming {
        ConnectionParameters current_{};
        bool valid_ = false, attempted_ = false;
    public:
        void reset_link(){current_={};valid_=false;attempted_=false;}
        void parameters(bool read_ok, ConnectionParameters p){
            valid_=read_ok && valid_parameters(p);
            current_=valid_ ? p : ConnectionParameters{};
        }
        // Reserve the one request before calling NimBLE. Rejection, a later
        // peer update, or a duplicate subscribe/auth event cannot retry it.
        bool consider(bool ready, uint16_t &supervision){
            if(!ready || attempted_ || !valid_ || !eligible(current_))return false;
            attempted_=true;
            supervision=current_.supervision;
            return true;
        }
    };
}
