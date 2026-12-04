#include "Application.h"
#include "watch_ui.h"
#include "esp_timer.h"
#include "esp_log.h"

// User-owned normal display behavior. No hardware I/O or LVGL calls here.
namespace watch_ui {
namespace {
    // Preserve the actual user-published 5 s default, not the historical 10 s.
    Settings desired{5000, 40, true, true};
    Settings applied{};
    bool settings_pending = true, settings_initialized = false;
    bool charger = false, pointer_held = false;
    int64_t activity_at = 0;
    constexpr TimerId inactivity_timer = 0; // reserved within global application IDs

    bool apply_settings() {
        if (!settings_pending) return false;
        const auto next = desired;
        if ((!settings_initialized || next.brightness_percent != applied.brightness_percent) &&
            display::set_brightness(next.brightness_percent) != ESP_OK) return false;
        if ((!settings_initialized || next.touch_wake != applied.touch_wake) &&
            input::set_touch_wake_enabled(next.touch_wake) != ESP_OK) return false;
        // Wrist is an independent feature; step counting is not touched.
        if (!settings_initialized || next.wrist_wake != applied.wrist_wake) {
            if (input::set_source_enabled(input::Source::Wrist, next.wrist_wake) != ESP_OK) return false;
        }
        const bool interval_changed = !settings_initialized || applied.inactivity_ms != next.inactivity_ms;
        applied = next;
        settings_initialized = true;
        settings_pending = false;
        return interval_changed;
    }

    void cancel_inactivity() {
        if (timer::is_running(inactivity_timer)) timer::stop(inactivity_timer);
    }
    void arm_inactivity() {
        if (!display::is_awake() || charger || pointer_held) {
            cancel_inactivity();
            return;
        }
        // Preserve the original deadline relative to the last activity even
        // when an interval is edited or a contact is cancelled on overflow.
        // The framework does not see or schedule this policy timestamp.
        const int64_t remaining = static_cast<int64_t>(applied.inactivity_ms) * 1000 -
            (esp_timer_get_time() - activity_at);
        if (remaining <= 0) {
            cancel_inactivity();
            display::sleep();
            return;
        }
        const auto ms = static_cast<uint32_t>((remaining + 999) / 1000);
        const auto err = timer::start(inactivity_timer, ms, false, TimerMode::DisplayAwake);
        // If user code exhausts the shared pool, do not silently substitute
        // a framework timeout. Stay awake until a later policy rearm succeeds.
        if (err != ESP_OK) ESP_LOGW("WatchPolicy", "Inactivity timer: %s", esp_err_to_name(err));
    }
}

Settings get_settings() { return desired; } // owner only, as in the original API
esp_err_t set_settings(const Settings &settings) {
    if (!is_owner_task()) return ESP_ERR_INVALID_STATE;
    if (settings.brightness_percent > 100 || settings.inactivity_ms == 0) return ESP_ERR_INVALID_ARG;
    const auto err = input::request_activity_update(); // one existing owner notification, no polling
    if (err != ESP_OK) return err;
    desired = settings;
    settings_pending = true;
    return ESP_OK;
}

namespace application {
namespace {
    void display_changed(const display::Status &status) {
        if (status.state == display::State::awake) {
            activity_at = esp_timer_get_time(); // timeout starts after successful show
            arm_inactivity();
        } else {
            pointer_held = false;
            cancel_inactivity();
        }
    }

    void update_policy(const input::Activity &in) {
        const bool interval_changed = apply_settings();
        const bool was_charger = charger, was_held = pointer_held;
        if (in.charger_valid) charger = in.charger_connected; // retain last valid indication
        pointer_held = in.pointer_held;
        if (!display::is_awake()) {
            if (in.key || charger || (in.wrist && applied.wrist_wake) ||
                (in.touch_press && applied.touch_wake)) display::wake();
            return;
        }
        const bool activity = in.key || in.touch_activity || (was_charger && !charger);
        if (activity) activity_at = esp_timer_get_time();
        // Wrist alone does not extend an already awake deadline. Do not
        // rearm on unrelated event/LVGL passes: only meaningful policy changes.
        if (activity || interval_changed || was_charger != charger || was_held != pointer_held)
            arm_inactivity();
    }

} // private default policy callbacks

    void policy::init() {
        const auto activity_err = input::set_activity_handler(update_policy);
        const auto transition_err = display::set_transition_handler(display_changed);
        if (activity_err != ESP_OK || transition_err != ESP_OK)
            ESP_LOGE("WatchPolicy", "Observer registration failed: %s / %s",
                     esp_err_to_name(activity_err), esp_err_to_name(transition_err));
        apply_settings();
    }

    bool policy::on_timer(TimerId id) {
        if (id != inactivity_timer) return false;
        if (display::is_awake() && !charger && !pointer_held) display::sleep();
        return true;
    }
}
}
