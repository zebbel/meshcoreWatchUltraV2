#pragma once

#include "PowerLockDiagnostics.h"
#include "esp_err.h"
#include <cstddef>
#include <cstdint>

namespace services::sleep_diagnostics_service {
    enum class Phase : uint8_t { disabled, starting, display_on, external_power, power_unknown, measuring, fault };
    struct Status {
        bool enabled = false;           // Requested, non-persistent
        bool callbacks_registered = false;
        bool display_asleep = false;    // Confirmed by WatchUI
        bool battery_only = false;      // Latest valid PMU and host observation
        Phase phase = Phase::disabled;
        esp_err_t last_error = ESP_OK;
        uint32_t windows = 0;
        uint64_t measured_us = 0;
        uint64_t known_sleep_us = 0;    // Successful/known-wake call durations (includes transitions)
        uint64_t ambiguous_us = 0;
        uint64_t longest_sleep_us = 0;
        uint64_t shortest_sleep_us = 0;
        uint64_t known_wakes = 0, skipped = 0, ambiguous = 0;
        uint64_t timer = 0, gpio = 0, bluetooth = 0, usb = 0, uart = 0, other = 0, multiple = 0;
        uint64_t lt10ms = 0, lt50ms = 0, lt100ms = 0, lt500ms = 0, ge500ms = 0;
        // An opportunity is only reported when the SDK actually invokes the
        // enter hook; locks/runnable tasks can prevent it from being called.
        uint64_t opportunities = 0;
        uint64_t expected_us = 0;
        bool consistent = true;
        power_lock_diagnostics::Snapshot application_locks{};
    };

    constexpr size_t max_sdk_locks = 64;
    struct LockRow {
        char name[16]{}; // ESP-IDF dump truncates names at 15 characters
        esp_pm_lock_type_t type = ESP_PM_NO_LIGHT_SLEEP;
        int arg = 0;
        unsigned active = 0;
        // Optional approximate sums of SDK counter deltas at Main's window
        // boundary samples. Not available for ambiguous/new/deleted names.
        bool timing_available = false;
        uint64_t window_held_us = 0, window_acquisitions = 0;
    };
    struct LockList {
        size_t count = 0;
        int64_t sampled_at_us = 0;
        uint32_t revision = 0;
        bool truncated = false;
        bool profiling = false;
        bool pending = false;
        esp_err_t last_error = ESP_OK;
    };

    void init();                     // Main, disabled on every boot
    void loop();                     // Existing Main pass, no scheduled tick
    esp_err_t set_enabled(bool enabled); // Task-safe request; applied by Main
    esp_err_t reset();               // Clear session, preserve enabled/physical lock states
    Status get_status();             // Thread-safe value snapshot
    void observe_display(bool asleep); // WatchUI: applied sleeping, before wake
    void refresh_locks();            // Explicit task-safe request, no I/O on caller
    LockList get_lock_list();
    // Read a consistent list revision (retry if a new sample intervened).
    bool get_lock_row(size_t index, uint32_t revision, LockRow &out);
}
