#pragma once

#include "PowerLockDiagnostics.h"
#include "esp_err.h"
#include <cstdint>

namespace services::sleep_diagnostics_service {
    enum class Phase : uint8_t { disabled, starting, display_on, external_power, power_unknown, measuring, fault };
    struct Status {
        bool enabled = false;           // Requested, non-persistent
        bool callbacks_registered = false;
        bool display_asleep = false;    // Confirmed by WatchUI
        bool battery_only = false;      // Last PMU/host observation; not refreshed while fully disabled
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

    void init();                     // Main, disabled on every boot
    void loop();                     // Existing Main pass, no scheduled tick
    esp_err_t set_enabled(bool enabled); // Task-safe request; applied by Main
    esp_err_t reset();               // Clear session, preserve enabled/physical lock states
    Status get_status();             // Thread-safe value snapshot
    void observe_display(bool asleep); // WatchUI: applied sleeping, before wake
}
