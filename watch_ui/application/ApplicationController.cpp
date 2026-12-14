#include "Application.h"
#include "Display.h"
#include "Input.h"
#include "SettingsStore.h"
#include "StatusOverlay.h"
#include "Navigation.h"
#include "screens.h"
#include "Buttons.h"
#include "Bluetooth.h"
#include "watch_ui.h"
#include "esp_log.h"
#include "PowerService.h"
#include "AXP2101.h"

namespace watch_ui {
    // Private application variables and helper functions.
    namespace{
        constexpr TimerId inactivity_timer = 0;

        bool charging = false;
        bool plugged = false;
        bool power_known = false;
        bool pairing = false;
        bool held = false;
        uint32_t boot_sequence = 0;
        uint32_t confirmation_sequence = 0;
        navigation::ScreenId timeout_page = navigation::none;

        // Identifies pages that have an inactivity timeout.
        bool interactive(){
            const auto page = navigation::requested();
            return page == SCREEN_ID_INFO || page == SCREEN_ID_MAIN || page == SCREEN_ID_SHUTDOWN;
        }

        void cancel_timeout(){
            if(timer::is_running(inactivity_timer)) (void)timer::stop(inactivity_timer);
            timeout_page = navigation::none;
        }

        // Only ordinary pages use this global inactivity timer.
        void arm_timeout(){
            cancel_timeout();
            if(held || !interactive() || pairing) return;
            const auto status = display::get_status();
            if(status.state != display::State::awake || !status.requested_awake) return;

            const auto &settings = application::settings_store::current();
            uint32_t ms = settings.main_timeout_ms;
            switch (navigation::requested()){
                case SCREEN_ID_INFO:
                    ms = settings.info_timeout_ms;
                    break;
            }

            if(timer::start(inactivity_timer, ms, false, TimerMode::DisplayAwake) == ESP_OK)
                timeout_page = navigation::requested();
        }

        /*
        Shows a page in three steps:
        1. Request the new page.
        2. Request display wake.
        3. Manage the inactivity timer.
        */
        void show(navigation::ScreenId next){
            const auto err = navigation::show(next);
            if(err != ESP_OK) return;

            display::wake();

            // On initial wake, the display transition callback arms the timer instead.
            arm_timeout();
        }

        // When an interactive page should close, either return to Charging or switch off the display.
        void sleep_or_charge(){
            if(charging){
                show(SCREEN_ID_CHARGING);
                return;
            }

            cancel_timeout();
            display::sleep();
        }

        // Reconcile current snapshots once for both events and owner activity.
        bool reconcile_watch_state(bool read_link){
            const bool old_charging = charging;
            const bool old_plugged = plugged;
            const bool old_pairing = pairing;
            const bool had_power = power_known;

            const auto battery = hardware::axp2101::get_battery_state();
            if(battery.valid){
                charging = battery.charging;
                plugged = battery.charger_connected;
                power_known = true;
            }

            const auto bluetooth_status = hardware::bluetooth::get_status();
            const bool connected = bluetooth_status.state == hardware::bluetooth::State::connected || bluetooth_status.state == hardware::bluetooth::State::authenticated;
            if(read_link) pairing = connected && !bluetooth_status.authenticated && bluetooth_status.active_pairing_pin != 0;

            // A sequence change is authoritative even if the UI event was lost.
            // Opening a page never requests power-off.
            using namespace services::power_service;
            const auto power = services::power_service::get_status();
            const bool confirmation = power.confirmation_sequence != confirmation_sequence;
            confirmation_sequence = power.confirmation_sequence;

            // Pairing has the highest ordinary-navigation priority.
            if(pairing){
                if(!old_pairing || navigation::requested() != SCREEN_ID_PAIRING || !display::get_status().requested_awake){
                    show(SCREEN_ID_PAIRING);
                    return true;
                }
                return false;
            }

            // Pairing has finished or was cancelled.
            // A fully charged battery does not keep the display awake indefinitely.
            if(old_pairing){
                show(charging ? SCREEN_ID_CHARGING : SCREEN_ID_INFO);
                return true;
            }

            // Charging has started.
            if(charging && !old_charging){
                show(SCREEN_ID_CHARGING);
                return true;
            }

            // Charging has stopped or USB was disconnected.
            if((old_charging && !charging) || (had_power && old_plugged && !plugged)){
                show(SCREEN_ID_INFO);
                return true;
            }

            if(confirmation && !power.ui_suspend_requested && (power.phase == Phase::idle || power.phase == Phase::failed)){
                show(SCREEN_ID_SHUTDOWN);
                return true;
            }

            return false;
        }

        // Called by the framework when the actual display state changes.
        void on_display_transition(const display::Status &s){
            // Refresh the persistent overlay before the first full-frame wake render.
            if(s.state == display::State::waking) application::status_overlay::refresh();
            if(s.state == display::State::awake){
                arm_timeout();
            }else{
                held = false;
                cancel_timeout();
            }
        }

        /*
        Process hardware input activity.
        BOOT controls navigation and sleep.
        Touch and wrist wake the Info page.
        Touch activity resets the inactivity timer.
        */
        void activity_handler(const input::Activity &in){
            const bool was_held = held;
            held = in.pointer_held;

            /*
            Activity::key combines keys and confirmation hints.
            Read the BOOT sequence to distinguish BOOT from POWER without relying on a queued button event.
            The sequence is seeded during initialization, so an already held key does not trigger an action at startup.
            */
            bool boot_press = false;
            if(in.key){
                const auto boot = hardware::buttons::get_status().boot;
                boot_press = boot.level_known && boot.press_sequence != boot_sequence;
                boot_sequence = boot.press_sequence;
            }

            const bool waking_input = boot_press || in.touch_press || in.wrist;

            if(reconcile_watch_state(waking_input) || pairing) return;

            const auto status = display::get_status();

            // BOOT button behavior.
            if(boot_press){
                if(!status.requested_awake || navigation::requested() == SCREEN_ID_CHARGING) show(SCREEN_ID_MAIN);
                else if(interactive()) sleep_or_charge();

                // Same-pass wrist or touch activity cannot undo the BOOT action.
                return;
            }

            // Wake the sleeping display.
            if(!status.requested_awake){
                const auto &settings = application::settings_store::current();
                if((in.touch_press && settings.touch_wake) || (in.wrist && settings.wrist_wake)) show(SCREEN_ID_INFO);
                return;
            }

            /*
            A held touchscreen contact prevents inactivity expiry.
            Releasing the touchscreen starts a full inactivity interval.
            Wrist activity alone never resets an already awake timer.
            */
            if(held) cancel_timeout();
            else if(was_held || in.touch_activity || (interactive() && timeout_page != navigation::requested())) arm_timeout();
            else if(!interactive() && timer::is_running(inactivity_timer)) cancel_timeout();
        }
    }

    namespace application {
        void controller::init(){
            input::GestureSettings gestures{};
            gestures.tap = true;
            gestures.double_tap = true;
            gestures.double_tap_ms = settings_store::current().double_tap_ms;

            input::configure_gestures(gestures);

            // Consume the touch that wakes the display.
            input::set_wake_touch_policy(input::WakeTouchPolicy::Consume);

            input::set_source_enabled(input::Source::Touch, true);
            input::set_source_enabled(input::Source::Boot, true);

            // Short POWER remains disabled. Mandatory long-key confirmation hints
            // are independent of this ordinary input gate.
            input::set_source_enabled(input::Source::Power, false);

            input::set_activity_handler(activity_handler);
            display::set_transition_handler(on_display_transition);

            for(const auto type : {
                EventType::BatteryStatusChanged,
                EventType::ChargerConnected,
                EventType::ChargerDisconnected,
                EventType::BluetoothLinkChanged,
                EventType::GpsStatusChanged,
                EventType::GpsFixAcquired,
                EventType::GpsFixLost,
                EventType::MeshCoreStateChanged,
                EventType::Overflow,
                EventType::Tap,
                EventType::DoubleTap,
                EventType::PowerStatusChanged,
                EventType::ShutdownConfirmation
            }){
                events::subscribe(type);
            }

            boot_sequence = hardware::buttons::get_status().boot.press_sequence;

            confirmation_sequence = services::power_service::get_status().confirmation_sequence;

            const auto loaded = load_settings();
            if(loaded == ESP_OK){
                ESP_LOGI("WatchApp", "Application settings loaded");
            }else{
                if (loaded == ESP_ERR_NOT_FOUND) ESP_LOGI("WatchApp", "No saved application settings; using defaults");
                reset_settings();
            }

            // Start dark unless charging or pairing requires the display to wake.
            if(!reconcile_watch_state(true)) navigation::show(SCREEN_ID_INFO);
        }

        bool controller::on_event(const UIEvent &event){
            switch(event.type()){
                // Battery and charger events.
                case EventType::BatteryStatusChanged:
                case EventType::ChargerConnected:
                case EventType::ChargerDisconnected:
                    reconcile_watch_state(false);
                    return false; // Allow the visible screen to update its widgets as well.

                // Events that require Bluetooth and battery state reconciliation.
                case EventType::BluetoothLinkChanged:
                case EventType::MeshCoreStateChanged:
                case EventType::Overflow:
                case EventType::PowerStatusChanged:
                case EventType::ShutdownConfirmation:
                    reconcile_watch_state(true);
                    return false; // Allow the visible screen to update its widgets as well.

                // Touchscreen gestures.
                case EventType::Tap:
                case EventType::DoubleTap:

                    // Pairing overrides ordinary navigation gestures.
                    if(reconcile_watch_state(true) || pairing) return true;

                    // Gestures are meaningful only on the fully visible page.
                    if(!display::get_status().requested_awake || navigation::visible() != navigation::requested()) return false;

                    // Tap on Charging: show Info.
                    if(navigation::requested() == SCREEN_ID_CHARGING){
                        show(SCREEN_ID_INFO);
                        return true;
                    }

                    // Double tap on Info: show Main.
                    if(navigation::requested() == SCREEN_ID_INFO && event.type() == EventType::DoubleTap){
                        show(SCREEN_ID_MAIN);
                        return true;
                    }

                    return false; // Allow the visible screen to update its widgets as well.

                default:
                    return false; // Allow the visible screen to update its widgets as well.
            }
        }

        bool controller::on_timer(TimerId id){
            if(id != inactivity_timer) return false;
            // Recheck the hardware context before changing the display state.
            if(!reconcile_watch_state(true) && !pairing && !held && interactive()){
                const auto status = display::get_status();
                if(status.state == display::State::awake && status.requested_awake){
                    if(timeout_page != navigation::requested()) arm_timeout();
                    else sleep_or_charge();
                }
            }

            return true;
        }
    }
}
