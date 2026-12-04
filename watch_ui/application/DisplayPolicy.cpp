#include "Application.h"
#include "Navigation.h"
#include "screens.h"
#include "Buttons.h"
#include "UiBindings.h"
#include "watch_ui.h"
#include "esp_log.h"
#include <initializer_list>

namespace watch_ui {
namespace {
    namespace bindings = application::ui_bindings;
    constexpr TimerId inactivity_timer = 0;
    constexpr uint32_t main_timeout_ms = 10000;
    Settings desired{}, applied{};
    bool settings_pending = true, settings_initialized = false;

    // Only the application decides which screen to show. The framework executes
    // our deferred navigation and display requests after callbacks return.
    navigation::ScreenId page = SCREEN_ID_INFO;
    bool charging = false, plugged = false, power_known = false;
    bool pairing = false, held = false;
    uint32_t boot_sequence = 0;

    void check(esp_err_t err, const char *operation) {
        if (err != ESP_OK) ESP_LOGW("WatchApp", "%s: %s", operation, esp_err_to_name(err));
    }
    bool interactive() { return page == SCREEN_ID_INFO || page == SCREEN_ID_MAIN; }
    void cancel_timeout() {
        if (timer::is_running(inactivity_timer)) check(timer::stop(inactivity_timer), "stop timeout");
    }
    void arm_timeout() {
        cancel_timeout();
        if (!interactive() || pairing || held || !display::is_awake() || !display::get_status().requested_awake) return;
        const uint32_t ms = page == SCREEN_ID_MAIN ? main_timeout_ms : applied.inactivity_ms;
        check(timer::start(inactivity_timer, ms, false, TimerMode::DisplayAwake), "start timeout");
    }
    void show(navigation::ScreenId next) {
        const auto err = navigation::show(next);
        if (err != ESP_OK) { check(err, "select page"); return; }
        page = next;
        check(display::wake(), "wake display");
        arm_timeout(); // on initial wake the transition callback arms it instead
    }
    void sleep_or_charge() {
        if (charging) { show(SCREEN_ID_CHARGING); return; }
        cancel_timeout();
        check(display::sleep(), "sleep display");
    }
    bool apply_settings() {
        if (!settings_pending) return false;
        auto err = display::set_brightness(desired.brightness_percent);
        if (err == ESP_OK) err = input::set_touch_wake_enabled(desired.touch_wake);
        if (err == ESP_OK) err = input::set_source_enabled(input::Source::Wrist, desired.wrist_wake);
        if (err != ESP_OK) { check(err, "apply settings"); return false; }
        const bool changed = !settings_initialized || desired.inactivity_ms != applied.inactivity_ms;
        applied = desired;
        settings_initialized = true;
        settings_pending = false;
        return changed;
    }

    // Use cached PMU state. Invalid samples never fabricate a disconnect.
    // Pairing takes priority; continue tracking power underneath that override.
    // Only genuine state transitions change pages or reset their timeouts.
    bool reconcile(bool read_link) {
        const bool old_charging = charging, old_plugged = plugged, old_pairing = pairing;
        const bool had_power = power_known;
        const auto b = bindings::read_battery_info();
        if (b.valid) { charging = b.charging; plugged = b.charger_connected; power_known = true; }
        if (read_link) pairing = bindings::read_bluetooth_info().pairing_active;
        if (pairing) {
            if (!old_pairing || page != SCREEN_ID_PAIRING || !display::get_status().requested_awake) {
                show(SCREEN_ID_PAIRING);
                return true;
            }
            return false;
        }
        if (old_pairing) {
            // Actual charging wins over USB presence at 100%: no indefinite
            // hold on an already full battery.
            show(charging ? SCREEN_ID_CHARGING : SCREEN_ID_INFO);
            return true;
        }
        if (charging && !old_charging) { show(SCREEN_ID_CHARGING); return true; }
        if ((old_charging && !charging) || (had_power && old_plugged && !plugged)) {
            show(SCREEN_ID_INFO);
            return true;
        }
        return false;
    }
    void on_display_transition(const display::Status &s) {
        if (s.state == display::State::awake) arm_timeout();
        else { held = false; cancel_timeout(); }
    }
    void on_activity(const input::Activity &in) {
        const bool changed_settings = apply_settings();
        const bool was_held = held;
        held = in.pointer_held;
        // Activity::key combines keys and confirmation hints. Read the BOOT
        // sequence to distinguish BOOT from POWER without relying on a queued
        // button event. Seeded on startup; no action for an already held key.
        bool boot_press = false;
        if (in.key) {
            const auto boot = hardware::buttons::get_status().boot;
            boot_press = boot.level_known && boot.press_sequence != boot_sequence;
            boot_sequence = boot.press_sequence;
        }
        const bool waking_input = boot_press || in.touch_press || in.wrist;
        // Recheck the latest pairing state on wake/interaction, not a new poll.
        if (reconcile(waking_input) || pairing) return;
        const auto status = display::get_status();
        if (boot_press) {
            if (!status.requested_awake) show(SCREEN_ID_MAIN);
            else if (page == SCREEN_ID_CHARGING) show(SCREEN_ID_MAIN);
            else if (interactive()) sleep_or_charge();
            return; // same-pass wrist/touch cannot undo BOOT sleep
        }
        if (!status.requested_awake) {
            if ((in.touch_press && applied.touch_wake) || (in.wrist && applied.wrist_wake)) show(SCREEN_ID_INFO);
            return;
        }
        // Accepted held contact prevents inactivity expiry. Release restarts
        // a full interval. Wrist activity alone never resets an awake timer.
        if (held) cancel_timeout();
        else if (was_held || in.touch_activity || changed_settings) arm_timeout();
    }
}

Settings get_settings() { return desired; }
esp_err_t set_settings(const Settings &settings) {
    if (!is_owner_task()) return ESP_ERR_INVALID_STATE;
    if (!settings.inactivity_ms || settings.brightness_percent > 100) return ESP_ERR_INVALID_ARG;
    const auto err = input::request_activity_update();
    if (err != ESP_OK) return err;
    desired = settings;
    settings_pending = true;
    return ESP_OK;
}

namespace application {
void policy::init() {
    input::GestureSettings gestures{};
    gestures.tap = true;
    gestures.double_tap = true;
    gestures.double_tap_ms = 300;
    check(input::configure_gestures(gestures), "gestures");
    check(input::set_wake_touch_policy(input::WakeTouchPolicy::Consume), "wake touch policy");
    check(input::set_source_enabled(input::Source::Touch, true), "touch source");
    check(input::set_source_enabled(input::Source::Boot, true), "BOOT source");
    check(input::set_source_enabled(input::Source::Power, false), "POWER source");
    check(input::set_activity_handler(on_activity), "activity observer");
    check(display::set_transition_handler(on_display_transition), "display observer");
    for (const auto type : {EventType::BatteryStatusChanged, EventType::ChargerConnected,
             EventType::ChargerDisconnected, EventType::BluetoothLinkChanged,
             EventType::MeshCoreStateChanged, EventType::Overflow, EventType::Tap, EventType::DoubleTap,
             EventType::PowerStatusChanged}) check(events::subscribe(type), "event subscription");
    boot_sequence = hardware::buttons::get_status().boot.press_sequence;
    apply_settings();
    // Start dark unless the initial authoritative context requires a screen.
    if (!reconcile(true)) check(navigation::show(SCREEN_ID_INFO), "initial selection");
}

bool policy::on_event(const UIEvent &event) {
    switch (event.type()) {
        case EventType::BatteryStatusChanged:
        case EventType::ChargerConnected:
        case EventType::ChargerDisconnected:
            reconcile(false); return false;
        case EventType::BluetoothLinkChanged:
        case EventType::MeshCoreStateChanged:
        case EventType::Overflow:
        case EventType::PowerStatusChanged:
            reconcile(true); return false; // allow screen to update widgets too
        case EventType::Tap:
        case EventType::DoubleTap:
            if (reconcile(true) || pairing) return true;
            // Gestures are meaningful only on the current fully visible page.
            if (!display::get_status().requested_awake || navigation::visible() != page) return false;
            if (page == SCREEN_ID_CHARGING) { show(SCREEN_ID_INFO); return true; }
            if (page == SCREEN_ID_INFO && event.type() == EventType::DoubleTap) {
                show(SCREEN_ID_MAIN); return true;
            }
            return false;
        default: return false;
    }
}
bool policy::on_timer(TimerId id) {
    if (id != inactivity_timer) return false;
    // Input observer runs before timers. Recheck context before changing power.
    if (!reconcile(true) && !pairing && !held && interactive() &&
        display::is_awake() && display::get_status().requested_awake) sleep_or_charge();
    return true;
}
}
}
