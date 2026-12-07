#pragma once
#include <stddef.h>
#include <stdint.h>


namespace meshcore::storage_config {
    constexpr uint32_t write_interval_seconds = 10 * 60;
    // Single contact capacity setting; MeshCorePort reads this at configure time.
    constexpr size_t max_contacts = 510;
    static_assert(max_contacts > 0 && max_contacts <= 510 && max_contacts % 2 == 0, "Companion v14 requires an even contact capacity from 2 to 510");
    constexpr size_t max_channels = 40;
}
