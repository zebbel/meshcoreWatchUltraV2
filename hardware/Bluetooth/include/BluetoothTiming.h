#pragma once
#include "Bluetooth.h"

namespace hardware::bluetooth {
    // GAP timing observations, copied under the existing data mutex. All
    // counters are boot-local modulo-2^32; no addresses, PINs or payloads.
    // Connection interval: 1.25 ms units; advertising range: 0.625 ms;
    // supervision timeout: 10 ms. Advertising values are requested, not measured.
    struct TimingDiagnostics {
        bool available=false, parameters_valid=false, transport_ready=false;
        bool interval_experiment=false, request_attempted=false, awaiting_update=false;
        State state=State::off;
        uint32_t connection_generation=0, change_sequence=0;
        uint16_t interval=0, latency=0, supervision=0;
        uint16_t adv_min=0, adv_max=0, request_from_interval=0;
        uint32_t requests=0, submit_failures=0, updates=0, update_failures=0;
        uint32_t disconnects=0;
        int last_submit_rc=0, last_update_rc=0, last_disconnect_reason=0;
    };
    TimingDiagnostics get_timing_diagnostics(); // task context only; no SDK query, polling or wake request
    // Separate segments interrupted by invalid PMU data are never treated as
    // a continuous stable BLE exposure, even if both endpoints match.
    constexpr bool same_timing(const TimingDiagnostics &a,const TimingDiagnostics &b){
        return a.available && b.available && !a.awaiting_update && !b.awaiting_update && a.interval_experiment==b.interval_experiment &&
               a.state==b.state && a.transport_ready==b.transport_ready &&
               a.connection_generation==b.connection_generation && a.change_sequence==b.change_sequence &&
               a.parameters_valid==b.parameters_valid && a.interval==b.interval && a.latency==b.latency &&
               a.supervision==b.supervision && a.adv_min==b.adv_min && a.adv_max==b.adv_max &&
               (a.state==State::advertising ? a.adv_min!=0 && a.adv_max>=a.adv_min :
                a.state==State::authenticated && a.transport_ready && a.parameters_valid);
    }
}
