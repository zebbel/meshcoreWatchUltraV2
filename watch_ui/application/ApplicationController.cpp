#include "Application.h"
#include "DailySteps.h"
#include "Display.h"
#include "Input.h"
#include "SettingsStore.h"
#include "StatusOverlay.h"
#include "Navigation.h"
#include "screens.h"
#include "Bluetooth.h"
#include "watch_ui.h"
#include "esp_log.h"
#include "PowerService.h"
#include "USBStorageService.h"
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
        // Optional status events run before activity in the same owner pass.
        // Preserve the priority of an automatic navigation change already made there.
        bool automatic_navigation_changed = false;
        navigation::ScreenId timeout_page = navigation::none;

        navigation::ScreenId keep_awake_page = navigation::none;

        bool keep_awake(){
            return keep_awake_page != navigation::none && keep_awake_page == navigation::requested();
        }

        void cancel_timeout(){
            if(timer::is_running(inactivity_timer)) (void)timer::stop(inactivity_timer);
            timeout_page = navigation::none;
        }

        // Only ordinary pages use this global inactivity timer.
        void arm_timeout(){
            cancel_timeout();
            if(held || pairing || keep_awake()) return;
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
        bool reconcile_watch_state(bool read_link, bool shutdown_confirmation_requested = false){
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

            if(read_link){
                const auto bluetooth_status = hardware::bluetooth::get_status();
                const bool connected = bluetooth_status.state == hardware::bluetooth::State::connected || bluetooth_status.state == hardware::bluetooth::State::authenticated;
                pairing = connected && !bluetooth_status.authenticated && bluetooth_status.active_pairing_pin != 0;
            }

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

            if(shutdown_confirmation_requested){
                // The framework supplies the request hint independently of optional events.
                // A fresh service check admits only an idle/failed transaction.
                using namespace services::power_service;
                const auto power = services::power_service::get_status();
                if(!power.ui_suspend_requested && (power.phase == Phase::idle || power.phase == Phase::failed)){
                    show(SCREEN_ID_SHUTDOWN);
                    return true;
                }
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
            application::daily_steps::update();
            const bool was_held = held;
            held = in.pointer_held;

            const bool waking_input = in.boot_button_pressed || in.touch_press || in.wrist;
            const bool shutdown_confirmation_requested = in.shutdown_confirmation_requested && !automatic_navigation_changed;
            automatic_navigation_changed = false;

            if(reconcile_watch_state(waking_input || in.shutdown_confirmation_requested, shutdown_confirmation_requested) || pairing) return;

            const auto status = display::get_status();

            // BOOT button behavior.
            if(in.boot_button_pressed){
                if(!status.requested_awake || navigation::requested() != SCREEN_ID_MAIN){
                    show(SCREEN_ID_MAIN);
                }else{
                    sleep_or_charge();
                }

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
            if(held || keep_awake()) cancel_timeout();
            else if(was_held || in.touch_activity || timeout_page != navigation::requested()) arm_timeout();
        }
    }

    namespace application {
        void controller::init(){
            input::GestureSettings gestures{};
            gestures.tap = true;
            gestures.double_tap = true;
            gestures.double_tap_ms = settings_store::current().double_tap_ms;
            gestures.swipe = true;
            gestures.swipe_distance_px = 60;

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
                EventType::UsbStorageStatusChanged
            }){
                events::subscribe(type);
            }

            const auto loaded = load_settings();
            if(loaded == ESP_OK){
                ESP_LOGI("WatchApp", "Application settings loaded");
            }else{
                if (loaded == ESP_ERR_NOT_FOUND) ESP_LOGI("WatchApp", "No saved application settings; using defaults");
                reset_settings();
            }

            services::usb_storage_service::set_auto_enabled(loaded == ESP_OK && get_settings().usb_auto_storage);

            // Start dark unless charging or pairing requires the display to wake.
            if(!reconcile_watch_state(true)) navigation::show(SCREEN_ID_INFO);
        }

        void controller::set_keep_awake(bool enabled){
            const auto page = navigation::selected();

            if(page == navigation::none) return;

            if(enabled){
                keep_awake_page = page;
                cancel_timeout();
            }else if(keep_awake_page == page){
                keep_awake_page = navigation::none;
                arm_timeout();
            }
        }

        bool controller::on_event(const UIEvent &event){
            switch(event.type()){
                case EventType::UsbStorageStatusChanged:
                    settings_store::prepare_usb_storage();
                    return false;

                // Battery and charger events.
                case EventType::BatteryStatusChanged:
                case EventType::ChargerConnected:
                case EventType::ChargerDisconnected:
                    automatic_navigation_changed |= reconcile_watch_state(false);
                    return false; // Allow the visible screen to update its widgets as well.

                // Events that require Bluetooth and battery state reconciliation.
                case EventType::BluetoothLinkChanged:
                case EventType::MeshCoreStateChanged:
                case EventType::Overflow:
                case EventType::PowerStatusChanged:
                    if(event.type() == EventType::Overflow) settings_store::prepare_usb_storage();
                    automatic_navigation_changed |= reconcile_watch_state(true);
                    return false; // Allow the visible screen to update its widgets as well.

                // Touchscreen gestures.
                case EventType::Tap:
                case EventType::DoubleTap:

                    // Pairing overrides ordinary navigation gestures.
                    if(reconcile_watch_state(true)){
                        automatic_navigation_changed = true;
                        return true;
                    }
                    if(pairing) return true;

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

        bool controller::on_timer(TimerId id) {
            if (id != inactivity_timer) return false;

            if (!reconcile_watch_state(true) && !pairing && !held && !keep_awake()) {
                const auto status = display::get_status();

                if (status.state == display::State::awake && status.requested_awake) {
                    if (timeout_page != navigation::requested())
                        arm_timeout();
                    else
                        sleep_or_charge();
                }
            }

            return true;
        }
    }
}
