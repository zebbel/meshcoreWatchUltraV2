#pragma once

#include "esp_pm.h"
#include <cstddef>
#include <cstdint>

namespace power_lock_diagnostics {
    // All project-owned lock handles have a serialized owner. Stable IDs
    // survive driver teardown/recreation (notably the GPS UART).
    enum class Id : uint8_t { usb_vbus, gps_uart, sd_active, lvgl_render, count };
    constexpr size_t lock_count = static_cast<size_t>(Id::count);
    struct LockTiming {
        const char *name = nullptr;
        esp_pm_lock_type_t type = ESP_PM_NO_LIGHT_SLEEP;
        uint32_t active = 0;       // Current references, even outside the window
        uint64_t held_us = 0;       // Union of held intervals within the windows
        uint64_t acquisitions = 0;  // 0 -> 1 transitions during windows
    };
    struct Snapshot {
        LockTiming locks[lock_count]{};
        uint64_t no_light_sleep_held_us = 0; // Union, not sum of individual locks
        int64_t sampled_at_us = 0; // Monotonic sample, when measuring only
    };

    // Task context; forward the actual SDK result without altering PM policy.
    esp_err_t acquire(esp_pm_lock_handle_t handle, Id id);
    esp_err_t release(esp_pm_lock_handle_t handle, Id id);
    // Single coordinating owner; all functions are task-safe, no blocking.
    int64_t begin_window();
    int64_t end_window();
    int64_t reset(); // Return the boundary timestamp (0 when not measuring)
    Snapshot get_snapshot();
}
