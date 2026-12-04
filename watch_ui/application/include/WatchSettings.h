#pragma once
#include "esp_err.h"
#include <stdint.h>

// User application settings. Kept in namespace watch_ui for compatibility
// with existing source; this header is owned by the application, not the
// framework. Historical value-initializer defaults remain source-compatible.
// The supplied application explicitly selects its 5000 ms startup default.
namespace watch_ui {
    // Owner task only; volatile, no persistence.
    struct Settings {
        uint32_t inactivity_ms = 5000;
        uint8_t brightness_percent = 40;
        bool touch_wake = true;
        bool wrist_wake = true;
    };
    Settings get_settings();
    esp_err_t set_settings(const Settings &settings);
}
