#pragma once

#include "esp_err.h"
#include <stdint.h>

namespace hardware::buttons {
    struct KeyState {
        bool level_known = false;
        bool pressed = false; // Only meaningful when level_known.
        uint32_t press_sequence = 0;
        uint32_t release_sequence = 0;
        uint32_t short_sequence = 0; // POWER only; PMU classification.
        uint32_t long_sequence = 0;  // POWER only; PMU classification.
        uint32_t dropped_events = 0; // New best-effort hints, not legacy POWER short.
        int64_t observed_at_us = 0;
    };
    struct Status {
        KeyState boot{};
        KeyState power{};
        esp_err_t boot_error = ESP_OK;
    };

    // Main-only startup and processing. A failed BOOT GPIO setup leaves POWER
    // functional through AXP2101. No UI action is performed by either driver.
    esp_err_t init();
    void loop();
    // Task-safe cached copies; no GPIO or I2C operations. The two snapshots
    // are independently consistent, not a simultaneous physical measurement.
    Status get_status();
}
