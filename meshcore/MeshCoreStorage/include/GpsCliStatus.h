#pragma once
#include <stdint.h>

namespace meshcore {
    // Boot-local, copied status for authenticated local CLI. This is not a
    // persistent setting or a wire-format structure, and owns no GPS resource.
    struct GpsCliStatus {
        enum class Phase : uint8_t { disabled, waiting, acquiring, tracking, releasing };
        enum class Fix : uint8_t { unavailable, live, cached, stale };
        bool enabled=false, powered=false, power_known=true;
        bool on_demand=false, streaming=false;
        uint32_t interval_seconds=0, timeout_seconds=0;
        Phase phase=Phase::disabled;
        bool position_requested=false, continuous_requested=false;
        uint8_t active_consumers=0, satellites=0;
        Fix fix=Fix::unavailable;
        int32_t latitude_e7=0, longitude_e7=0;
        int64_t age_us=-1;
    };
}
