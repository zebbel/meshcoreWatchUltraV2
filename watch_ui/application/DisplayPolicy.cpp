#include "Application.h"
#include "watch_ui.h"
#include "BHI260AP.h"
#include "esp_timer.h"

// User-owned normal display behavior. This is the initial policy migration,
// not a requirement of the display controller. No LVGL or panel I/O here.
namespace watch_ui {
namespace {
    // These are user-owned initial defaults; the old Settings type remains
    // available for source compatibility during the incremental migration.
    Settings desired{10000, 40, true, true};
    Settings applied{};
    bool settings_pending = true, settings_initialized = false;
    bool charger = false, pointer_held = false;
    int64_t activity_at = 0;

    void apply_settings() {
        if (!settings_pending) return;
        const auto next = desired;
        // The framework accepts requests only while the UI is operational.
        // A concurrent shutdown request can defer application until recovery.
        if ((!settings_initialized || next.brightness_percent != applied.brightness_percent) &&
            display::set_brightness(next.brightness_percent) != ESP_OK) return;
        if ((!settings_initialized || next.touch_wake != applied.touch_wake) &&
            input::set_touch_wake_enabled(next.touch_wake) != ESP_OK) return;
        // Wrist is an independent feature; step counting is not touched.
        if (!settings_initialized || next.wrist_wake != applied.wrist_wake) {
            namespace motion = hardware::bhi260ap;
            const bool enabled = (motion::get_status().requested & motion::bit(motion::Feature::wrist)) != 0;
            if (enabled != next.wrist_wake)
                motion::request_enabled(motion::Feature::wrist, next.wrist_wake);
        }
        applied = next;
        settings_initialized = true;
        settings_pending = false;
    }
}

Settings get_settings() { return desired; } // owner only, as in the original API
esp_err_t set_settings(const Settings &settings) {
    if (!is_owner_task()) return ESP_ERR_INVALID_STATE;
    if (settings.brightness_percent > 100 || settings.inactivity_ms == 0) return ESP_ERR_INVALID_ARG;
    desired = settings;
    settings_pending = true;
    return ESP_OK;
}

namespace application {
    void policy::init() { apply_settings(); }

    void display_changed(const display::Status &status) {
        if (status.state == display::State::awake)
            activity_at = esp_timer_get_time(); // timeout starts after successful show
        else
            pointer_held = false;
    }

    void update_policy(const PolicyInput &in) {
        apply_settings();
        const bool was_charger = charger;
        if (in.charger_valid) charger = in.charger_connected; // retain last valid indication
        pointer_held = in.pointer_held;
        const int64_t t = esp_timer_get_time();
        if (!display::is_awake()) {
            if (in.key || charger || (in.wrist && applied.wrist_wake) ||
                (in.touch_press && applied.touch_wake)) display::wake();
            return;
        }
        if (in.key || in.touch_activity || (was_charger && !charger)) activity_at = t;
        // A wrist gesture alone does not extend an already awake deadline.
        if (!charger && !pointer_held &&
            t - activity_at >= static_cast<int64_t>(applied.inactivity_ms) * 1000)
            display::sleep();
    }

    int64_t next_policy_deadline_us() {
        if (settings_pending) return esp_timer_get_time();
        if (!display::is_awake() || charger || pointer_held) return -1;
        return activity_at + static_cast<int64_t>(applied.inactivity_ms) * 1000;
    }
}
}
