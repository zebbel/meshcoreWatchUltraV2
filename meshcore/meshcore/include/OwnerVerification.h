#pragma once
#include <stdint.h>
// Only implemented in hardware-verification builds; no changes to Runtime,
// command layouts, public production snapshots or permanent task allocations.
namespace meshcore::verification {
    struct OwnerMetrics {
        uint64_t acquisitions=0, max_hold_us=0, max_wait_us=0;
        uint64_t service_passes=0, engine_passes=0, ble_passes=0, backlogged_passes=0, commands_serviced=0;
        uint64_t backlogged_engine_passes=0, backlogged_ble_passes=0;
        uint32_t max_commands_per_pass=0, queue_high_water=0, queue_full_rejections=0;
    };
    // Coherent copy, using the same snapshot mutex. Includes measurements from
    // startup; wall-clock hold samples include preemption and instrumentation.
    OwnerMetrics owner_metrics();
}
