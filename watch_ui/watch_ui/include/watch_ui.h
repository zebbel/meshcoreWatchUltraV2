#pragma once

#include "esp_err.h"
#include "Display.h"
#include "Timer.h"
#include <stdint.h>

namespace watch_ui {
    // Main-only startup and existing loop; no LVGL or panel I/O from Main
    // after the task starts. Loop forwards changed cached hardware snapshots.
    void init();
    void loop();
    bool is_owner_task(); // Task context; false until the owner handle exists.

    namespace eez {
        // Owner-only deferred binding refresh, coalesced until awake.
        // No periodic ui_tick; LVGL scheduling remains independent.
        esp_err_t request_refresh();
    }

    namespace input {
        // Stage 8.1 transitional mechanism: choose normal touch scanning
        // (wake_only) or controller sleep while the display is off. Active
        // display still has normal LVGL touch. No automatic display wake.
        // Owner-only deferred request; applied mode is in CST9217::get_status.
        esp_err_t set_touch_wake_enabled(bool enabled);
    }

    // Compatibility adapter implemented by the initial USER application,
    // not display-controller policy. Replace with user settings as Stage 8
    // progresses. Owner task only, volatile, no persistence.
    struct Settings {
        uint32_t inactivity_ms = 10000;
        uint8_t brightness_percent = 40;
        bool touch_wake = true;
        bool wrist_wake = true;
    };
    Settings get_settings();
    esp_err_t set_settings(const Settings &settings);
}
