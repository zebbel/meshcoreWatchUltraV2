#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace watch_ui::input {
    enum class Source : uint8_t { Touch, Wrist, Boot, Power };
    enum class WakeTouchPolicy : uint8_t { Consume, ForwardIfHeld };
    struct GestureSettings {
        bool tap = false, double_tap = false, long_press = false, swipe = false;
        uint32_t long_press_ms = 600, double_tap_ms = 300;
        uint16_t swipe_distance_px = 60, tap_tolerance_px = 15;
    };
    // Owner-only requests. Touch controls scanning in both display states;
    // wrist controls only the wrist sensor. Boot/Power gate ordinary UI hints,
    // never physical CPU wake, PMU cutoff or mandatory shutdown confirmation.
    esp_err_t set_source_enabled(Source source, bool enabled);
    // Compatibility: controls off-screen scanning only, not active touch.
    esp_err_t set_touch_wake_enabled(bool enabled);
    esp_err_t set_wake_touch_policy(WakeTouchPolicy policy);
    // Changing recognition settings cancels pending recognition, not a native click.
    esp_err_t configure_gestures(const GestureSettings &settings);
    GestureSettings get_gesture_settings(); // owner only
    // Derived BOOT classification; zero disables it. POWER remains PMU-owned.
    esp_err_t set_boot_long_press_ms(uint32_t ms);
    // Opt-in diagnostics on actual wrist sequence/configuration changes only.
    esp_err_t set_wrist_diagnostics(bool enabled);
    // One explicit cached status dump; no sensor I/O, no periodic polling.
    esp_err_t log_wrist_status();
}
