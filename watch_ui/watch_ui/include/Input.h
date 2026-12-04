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
    // Reconciled input observations, independent of optional event queues.
    // Changes may coalesce; these flags are not physical edge counts.
    struct Activity {
        bool key = false;            // BOOT press / POWER short / confirmation hint
        bool wrist = false;
        bool touch_press = false;    // observed touch press sequence changed
        bool charger_valid = false;
        bool charger_connected = false;
        bool touch_activity = false; // accepted native or captured awake contact change
        bool pointer_held = false;   // accepted/captured awake contact, not a suppressed wake contact
    };
    using ActivityHandler = void (*)(const Activity &);
    // Optional single owner callback. nullptr removes it. Register during
    // application::init() for initial charger sample and subsequent normal
    // owner passes, after input/event processing and before timers. No new
    // polling/deadline; not a periodic tick. Suspended on shutdown/fault.
    esp_err_t set_activity_handler(ActivityHandler handler);
    // Explicitly request one owner pass (e.g. deferred application settings).
    // Does not read hardware, wake the panel, or generate input observations.
    esp_err_t request_activity_update();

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
