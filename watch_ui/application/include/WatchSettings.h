#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace watch_ui {
    // Owner task only; volatile settings. inactivity_ms controls Info;
    // Main always has its separately defined 10 s timeout.
    struct Settings {
        uint32_t inactivity_ms = 5000;
        uint32_t main_timeout_ms = 10000;
        uint8_t brightness_percent = 40;
        bool touch_wake = true;
        bool wrist_wake = true;
    };
    Settings get_settings();
    esp_err_t set_settings(const Settings &settings);
}
