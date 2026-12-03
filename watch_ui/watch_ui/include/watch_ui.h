#pragma once

#include "esp_err.h"
#include <stdint.h>

namespace watch_ui {
    // Main-only startup and existing loop; no LVGL or panel I/O from Main
    // after the task starts. Loop forwards changed cached hardware snapshots.
    void init();
    void loop();

    struct Settings {
        uint32_t inactivity_ms = 10000;
        uint8_t brightness_percent = 40;
        bool touch_wake = true;
        bool wrist_wake = true;
    };
    // WatchUI-task-only APIs (including EEZ/application callbacks).
    // Volatile settings. Applied by the owner after callbacks return.
    // No persistent format, explicit shutdown or screen selection.
    Settings get_settings();
    esp_err_t set_settings(const Settings &settings);
}
