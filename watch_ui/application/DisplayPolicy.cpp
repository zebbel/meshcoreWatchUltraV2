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

        navigation::ScreenId active_page = SCREEN_ID_INFO;
        bool charging = false;
        bool plugged = false;
        bool power_known = false;
        bool pairing = false;
        bool held = false;
        uint32_t boot_sequence = 0;
        uint32_t confirmation_sequence = 0;
        navigation::ScreenId modal_page = navigation::none;
        navigation::ScreenId return_page = SCREEN_ID_INFO;
        bool return_awake = false;
        void arm_timeout();
        bool update_watch_state(bool read_link);

        // Identifies pages that have an inactivity timeout.
        bool interactive(){ return active_page == SCREEN_ID_INFO || active_page == SCREEN_ID_MAIN; }

        void cancel_timeout(){
            if(timer::is_running(inactivity_timer)) (void)timer::stop(inactivity_timer);
        }

        // Only ordinary pages use this global inactivity timer.
        void arm_timeout(){
            cancel_timeout();
            if(held || modal_page != navigation::none || !interactive() || pairing) return;
            const auto status = display::get_status();
            if(status.state != display::State::awake || !status.requested_awake) return;

            const auto &settings = application::settings_store::current();
            const uint32_t ms = active_page == SCREEN_ID_MAIN ? settings.main_timeout_ms : settings.inactivity_ms;
            timer::start(inactivity_timer, ms, false, TimerMode::DisplayAwake);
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

            active_page = next;
            display::wake();

            // On initial wake, the display transition callback arms the timer instead.
            arm_timeout();
        }

        // When Info or Main should close, either return to Charging or switch off the display.
        void sleep_or_charge(){
            if(charging){
                show(SCREEN_ID_CHARGING);
                return;
            }

            cancel_timeout();
            display::sleep();
        }

        // Save navigation context, not screen-specific workflow state.
        void open_modal(navigation::ScreenId next){
            if(modal_page != navigation::none) return;
            const auto previous = navigation::requested();
            if(previous == navigation::none || previous == next) return;
            const bool was_awake = display::get_status().requested_awake;
            if(navigation::show(next) != ESP_OK) return;
            if(display::wake() != ESP_OK){
                (void)navigation::show(previous);
                return;
            }
            return_page = previous;
            return_awake = was_awake;
            modal_page = active_page = next;
            cancel_timeout();
        }

        // Keep modal ownership until the deferred selection actually leaves it.
        // A forced hold can discard an uncommitted navigation request.
        void reconcile_modal_navigation(){
            if(modal_page == navigation::none) return;
            const auto target = navigation::requested();
            if(navigation::selected() == modal_page || target == modal_page) return;
            modal_page = navigation::none;
            active_page = target;
            arm_timeout();
        }

        // The confirmation sequence remains authoritative even if a UI event
        // was coalesced or dropped. Opening a page never requests power-off.
        void reconcile_confirmation(){
            reconcile_modal_navigation();
            using namespace services::power_service;
            const auto status = services::power_service::get_status();
            if(status.confirmation_sequence == confirmation_sequence) return;
            confirmation_sequence = status.confirmation_sequence;
            // Do not open a new confirmation over an already running shutdown.
            if(status.ui_suspend_requested || (status.phase != Phase::idle && status.phase != Phase::failed)) return;
            open_modal(SCREEN_ID_SHUTDOWN);
        }

        /*
        Reconcile the application state with the current battery and Bluetooth status.
        Invalid PMU samples never fabricate a disconnect.
        Pairing takes priority over all ordinary pages.
        Only genuine state transitions change pages or reset their timeouts.
        */
        bool update_watch_state(bool read_link){
            reconcile_modal_navigation();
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

            // Keep normal navigation context current without replacing a modal page.
            if(modal_page != navigation::none) return false;

            // Pairing has the highest ordinary-navigation priority.
            if(pairing){
                if(!old_pairing || active_page != SCREEN_ID_PAIRING || !display::get_status().requested_awake){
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
        void on_activity(const input::Activity &in){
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

            const bool changed = update_watch_state(waking_input);
            reconcile_confirmation();
            // Modal pages receive their own activity callback from the framework.
            if(modal_page != navigation::none || changed || pairing) return;

            const auto status = display::get_status();

            // BOOT button behavior.
            if(boot_press){
                if(!status.requested_awake || active_page == SCREEN_ID_CHARGING) show(SCREEN_ID_MAIN);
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
            else if(was_held || in.touch_activity) arm_timeout();
        }
    }

    namespace application {
        esp_err_t policy::apply_settings(const Settings &next, Settings &accepted){
            const bool timeout_changed = active_page == SCREEN_ID_MAIN ? next.main_timeout_ms != accepted.main_timeout_ms : next.inactivity_ms != accepted.inactivity_ms;

            auto err = display::set_brightness(active_page == SCREEN_ID_CHARGING ? next.charging_brightness_percent : next.brightness_percent);
            if(err != ESP_OK){
                return err;
            }
            accepted.brightness_percent = next.brightness_percent;
            accepted.charging_brightness_percent = next.charging_brightness_percent;

            err = input::set_touch_wake_enabled(next.touch_wake);
            if(err != ESP_OK){
                return err;
            }
            accepted.touch_wake = next.touch_wake;

            err = input::set_source_enabled(input::Source::Wrist, next.wrist_wake);
            if(err != ESP_OK){
                return err;
            }
            accepted.wrist_wake = next.wrist_wake;

            auto gestures = input::get_gesture_settings();
            if(next.double_tap_ms != gestures.double_tap_ms){
                gestures.double_tap_ms = next.double_tap_ms;
                err = input::configure_gestures(gestures);
                if(err != ESP_OK){
                    return err;
                }
            }

            // All framework requests were accepted. This also copies future
            // application-only fields without another persistence/apply path.
            accepted = next;
            if(timeout_changed && interactive()) arm_timeout();
            // Let the selected modal controller observe its own updated settings.
            if(modal_page != navigation::none) (void)input::request_activity_update();
            return ESP_OK;
        }

        void policy::init(){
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

            input::set_activity_handler(on_activity);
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
            if(!update_watch_state(true)) navigation::show(SCREEN_ID_INFO);
        }

        bool policy::on_event(const UIEvent &event){
            switch(event.type()){
                // Battery and charger events.
                case EventType::BatteryStatusChanged:
                case EventType::ChargerConnected:
                case EventType::ChargerDisconnected:
                    update_watch_state(false);
                    reconcile_confirmation();
                    return false;

                // Events that require Bluetooth and battery state reconciliation.
                case EventType::BluetoothLinkChanged:
                case EventType::MeshCoreStateChanged:
                case EventType::Overflow:
                case EventType::PowerStatusChanged:
                case EventType::ShutdownConfirmation:
                    update_watch_state(true);
                    reconcile_confirmation();
                    return false; // Allow the visible screen to update its widgets as well.

                // Touchscreen gestures.
                case EventType::Tap:
                case EventType::DoubleTap:

                    reconcile_confirmation();
                    // Ordinary navigation gestures must not dismiss a modal page.
                    if(modal_page != navigation::none) return true;
                    // Pairing overrides ordinary navigation.
                    if(update_watch_state(true) || pairing) return true;

                    // Gestures are meaningful only on the fully visible page.
                    if(!display::get_status().requested_awake || navigation::visible() != active_page) return false;

                    // Tap on Charging: show Info.
                    if(active_page == SCREEN_ID_CHARGING){
                        show(SCREEN_ID_INFO);
                        return true;
                    }

                    // Double tap on Info: show Main.
                    if(active_page == SCREEN_ID_INFO && event.type() == EventType::DoubleTap){
                        show(SCREEN_ID_MAIN);
                        return true;
                    }

                    return false;

                default:
                    return false;
            }
        }

        bool policy::is_modal_page(navigation::ScreenId page){
            return page != navigation::none && modal_page == page;
        }

        esp_err_t policy::dismiss_modal(navigation::ScreenId page, bool timed_out){
            if(!is_modal_page(page) || navigation::selected() != page || navigation::requested() != page) return ESP_ERR_INVALID_STATE;
            update_watch_state(true); // Refresh priority before restoring navigation.

            navigation::ScreenId next = return_page;
            if (pairing) next = SCREEN_ID_PAIRING;
            else if (charging) next = SCREEN_ID_CHARGING;
            else if (next == SCREEN_ID_PAIRING || next == SCREEN_ID_CHARGING) next = SCREEN_ID_INFO;
            
            const bool awake = pairing || charging || (!timed_out && return_awake);
            const auto result = navigation::show(next);
            if(result != ESP_OK) return result;

            // The screen remains the logical modal owner until on_exit. If a
            // hold cancels this queued return, its workflow remains intact.
            if(awake) (void)display::wake();
            else (void)display::sleep();
            (void)input::request_activity_update();
            return ESP_OK;
        }

        bool policy::on_timer(TimerId id){
            if(id != inactivity_timer) return false;
            reconcile_confirmation();
            if(modal_page != navigation::none) return true;

            // Recheck the hardware context before changing the display state.
            if(!update_watch_state(true) && !pairing && !held && interactive()){
                const auto status = display::get_status();
                if(status.state == display::State::awake && status.requested_awake) sleep_or_charge();
            }

            return true;
        }
    }
}
