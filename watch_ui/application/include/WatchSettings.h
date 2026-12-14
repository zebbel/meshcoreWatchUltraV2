#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace watch_ui {
    // Application-owned preferences. All functions are WatchUI-owner-only.
    struct Settings {
#define WATCH_SETTING(type, member, section, key, initial, minimum, maximum) type member = initial;
#include "WatchSettingsFields.inc"
#undef WATCH_SETTING
    };

    Settings get_settings();
    // Apply to RAM only. Active timeout intervals remain unchanged until
    // their next start. If a hardware request fails, previously accepted
    // fields remain effective; inspect get_settings() before retrying/saving.
    esp_err_t set_settings(const Settings &settings);
    // Synchronous SD operations, only at startup or explicit user actions.
    // Failed reads preserve RAM. No file is written by load or reset.
    esp_err_t load_settings();
    esp_err_t save_settings();
    esp_err_t reset_settings(); // Apply defaults in RAM; save explicitly.
    bool settings_dirty(); // No confirmed primary file, or RAM differs from it.
}
