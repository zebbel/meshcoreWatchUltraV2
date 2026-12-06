#pragma once
#include "BluetoothTiming.h"

namespace hardware::bluetooth::detail {
    // Stage 9.3.1 A/B: the only behavioral difference between packages.
    // A observes; B may request a longer interval once per ready connection.
    inline constexpr bool request_longer_interval=true;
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
    public:
        TimingDiagnostics value{};
        void changed(){++value.change_sequence;}
        void reset_link(){
            value.parameters_valid=false;
            value.interval=value.latency=value.supervision=0;
            value.adv_min=value.adv_max=value.request_from_interval=0;
            value.request_attempted=false;value.awaiting_update=false;
            value.last_submit_rc=value.last_update_rc=0;
            changed();
        }
        void disconnected(int reason){++value.disconnects;value.last_disconnect_reason=reason;}
        void advertising(uint16_t min,uint16_t max){
            value.adv_min=min;value.adv_max=max;changed();
        }
        void parameters(bool read_ok,ConnectionParameters p){
            const bool valid=read_ok&&valid_parameters(p);
            if(!valid)p={};
            if(value.parameters_valid!=valid || value.interval!=p.interval ||
               value.latency!=p.latency || value.supervision!=p.supervision) changed();
            value.parameters_valid=valid;value.interval=p.interval;
            value.latency=p.latency;value.supervision=p.supervision;
        }
        bool consider(bool enabled,bool ready){
            if(!enabled || !ready || value.request_attempted || !value.parameters_valid ||
               !eligible({value.interval,value.latency,value.supervision}))return false;
            value.request_attempted=true;value.awaiting_update=true;
            value.request_from_interval=value.interval;
            ++value.requests;changed();return true;
        }
        void submitted(int rc){value.last_submit_rc=rc;if(rc){++value.submit_failures;value.awaiting_update=false;changed();}}
        void updated(int rc,bool read_ok,ConnectionParameters p){
            ++value.updates;value.last_update_rc=rc;value.awaiting_update=false;if(rc)++value.update_failures;
            // Even a rejected or unchanged update makes the window nonstationary.
            changed();parameters(read_ok,p);
        }
    };
}
