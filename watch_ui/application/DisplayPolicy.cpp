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
#include "screens/ShutdownScreen.h"
#include <initializer_list>
#include "AXP2101.h"

namespace watch_ui {
    // Private application variables and helper functions.
    namespace{
        constexpr TimerId inactivity_timer = 0;
        namespace power_service = services::power_service;

        navigation::ScreenId page = SCREEN_ID_INFO;
        bool charging = false;
        bool plugged = false;
        bool power_known = false;
        bool pairing = false;
        bool held = false;
        uint32_t boot_sequence = 0;
        uint32_t confirmation_sequence = 0;
        navigation::ScreenId return_page = SCREEN_ID_INFO;
        bool return_awake = false;
        void close_shutdown_prompt(bool timed_out = false);
        void arm_timeout();
        bool update_watch_state(bool read_link);

        void check(esp_err_t err, const char *operation){
            if(err != ESP_OK) ESP_LOGW("WatchApp", "%s: %s", operation, esp_err_to_name(err));
        }

        // Identifies pages that have an inactivity timeout.
        bool interactive(){ return page == SCREEN_ID_INFO || page == SCREEN_ID_MAIN; }

        // Stops the inactivity timer if it is currently running.
        void cancel_timeout(){
            if(timer::is_running(inactivity_timer)) check(timer::stop(inactivity_timer), "stop timeout");
        }

        // Starts the inactivity timer if the current application state requires one.
        void arm_timeout(){
            cancel_timeout();
            if(held) return;
            const auto status = display::get_status();
            const auto &screen = application::get_shutdown_screen();
            if(status.state != display::State::awake || !status.requested_awake || screen.in_progress()) return;
            if(screen.active()){
                check(timer::start(inactivity_timer, application::settings_store::current().shutdown_confirmation_timeout_ms, false, TimerMode::DisplayAwake), "shutdown prompt timeout");
                return;
            }
            if(!interactive() || pairing) return;

            const auto &settings = application::settings_store::current();
            const uint32_t ms = page == SCREEN_ID_MAIN ? settings.main_timeout_ms : settings.inactivity_ms;
            check(timer::start(inactivity_timer, ms, false, TimerMode::DisplayAwake), "start timeout");
        }

        /*
        Shows a page in three steps:
        1. Request the new page.
        2. Request display wake.
        3. Manage the inactivity timer.
        */
        void show(navigation::ScreenId next){
            const auto err = navigation::show(next);
            if(err != ESP_OK){
                check(err, "select page");
                return;
            }

            page = next;
            check(display::wake(), "wake display");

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
            check(display::sleep(), "sleep display");
        }

        // A shutdown prompt is a normal registered EEZ screen. Cache the
        // previous page/display target; ordinary navigation is suspended only
        // while this screen owns the explicit confirmation interaction.
        void close_shutdown_prompt(bool timed_out){
            auto &screen = application::get_shutdown_screen();
            if(!screen.active() || screen.in_progress()) return;
            update_watch_state(true); // cache current charging/pairing before exit
            const auto next = pairing ? SCREEN_ID_PAIRING : charging ? SCREEN_ID_CHARGING : return_page == SCREEN_ID_MAIN ? SCREEN_ID_MAIN : SCREEN_ID_INFO;
            const bool awake = pairing || charging || (!timed_out && return_awake);
            const auto err = navigation::show(next);
            if(err != ESP_OK){
                // A concurrent forced hold can reject navigation. Keep the
                // prompt intact instead of stranding a disabled screen.
                check(err, "leave shutdown page");
                arm_timeout();
                return;
            }
            screen.close();
            page = next;
            if(awake){
                check(display::wake(), "restore display");
                arm_timeout();
            }else{
                cancel_timeout();
                check(display::sleep(), "restore sleeping display");
            }
        }
        void open_shutdown_prompt(const power_service::Status &status){
            auto &screen = application::get_shutdown_screen();
            if(!screen.open(status)) return;
            return_page = page;
            return_awake = display::get_status().requested_awake;
            const auto selected = navigation::show(SCREEN_ID_SHUTDOWN);
            if(selected != ESP_OK){
                screen.close();
                check(selected, "select shutdown page");
                return;
            }
            const auto wake = display::wake();
            if(wake != ESP_OK){
                screen.close();
                (void)navigation::show(return_page);
                check(wake, "wake shutdown page");
                return;
            }
            page = SCREEN_ID_SHUTDOWN;
            arm_timeout();
        }
        // Reconcile cached sequence even if the optional event queue overflowed.
        // Opening a page never submits a shutdown request.
        bool reconcile_shutdown(){
            const auto status = power_service::get_status();
            auto &screen = application::get_shutdown_screen();
            if(status.confirmation_sequence != confirmation_sequence){
                confirmation_sequence = status.confirmation_sequence;
                open_shutdown_prompt(status);
            }
            const bool was_requested = screen.in_progress();
            screen.refresh(status);
            if(screen.active() && screen.failed()){
                const auto display_status = display::get_status();
                if(!display_status.shutdown_held && !display_status.requested_awake) check(display::wake(), "show shutdown failure");
                if(was_requested) arm_timeout();
            }
            return screen.active();
        }

        /*
        Reconcile the application state with the current battery and Bluetooth status.
        Invalid PMU samples never fabricate a disconnect.
        Pairing takes priority over all ordinary pages.
        Only genuine state transitions change pages or reset their timeouts.
        */
        bool update_watch_state(bool read_link){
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

            // While the explicit shutdown page is active, update snapshots
            // without replacing it with a charging or pairing page.
            if(application::get_shutdown_screen().active()) return false;

            // Pairing has the highest ordinary-navigation priority.
            if(pairing){
                if(!old_pairing || page != SCREEN_ID_PAIRING || !display::get_status().requested_awake){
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

            // Recheck ordinary state under the shutdown page; no ordinary navigation
            // gestures or BOOT actions may confirm the power-off request.
            const bool changed = update_watch_state(waking_input);
            if(reconcile_shutdown()){
                if (application::get_shutdown_screen().in_progress()) return;
                if (boot_press) close_shutdown_prompt();
                else if (held) cancel_timeout();
                else if (was_held || in.touch_activity) arm_timeout();
                return;
            }
            if(changed || pairing) return;

            const auto status = display::get_status();

            // BOOT button behavior.
            if(boot_press){
                if(!status.requested_awake || page == SCREEN_ID_CHARGING) show(SCREEN_ID_MAIN);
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
            const bool timeout_changed = page == SCREEN_ID_MAIN ? next.main_timeout_ms != accepted.main_timeout_ms : next.inactivity_ms != accepted.inactivity_ms;
            const bool shutdown_timeout_changed = next.shutdown_confirmation_timeout_ms != accepted.shutdown_confirmation_timeout_ms;

            auto err = display::set_brightness(page == SCREEN_ID_CHARGING ? next.charging_brightness_percent : next.brightness_percent);
            if(err != ESP_OK){
                check(err, "brightness");
                return err;
            }
            accepted.brightness_percent = next.brightness_percent;
            accepted.charging_brightness_percent = next.charging_brightness_percent;

            err = input::set_touch_wake_enabled(next.touch_wake);
            if(err != ESP_OK){
                check(err, "touch wake");
                return err;
            }
            accepted.touch_wake = next.touch_wake;

            err = input::set_source_enabled(input::Source::Wrist, next.wrist_wake);
            if(err != ESP_OK){
                check(err, "wrist wake");
                return err;
            }
            accepted.wrist_wake = next.wrist_wake;

            auto gestures = input::get_gesture_settings();
            if(next.double_tap_ms != gestures.double_tap_ms){
                gestures.double_tap_ms = next.double_tap_ms;
                err = input::configure_gestures(gestures);
                if(err != ESP_OK){
                    check(err, "gestures");
                    return err;
                }
            }

            // All framework requests were accepted. This also copies future
            // application-only fields without another persistence/apply path.
            accepted = next;
            if((timeout_changed && interactive()) || (shutdown_timeout_changed && get_shutdown_screen().active())) arm_timeout();
            return ESP_OK;
        }

        void policy::init(){
            input::GestureSettings gestures{};
            gestures.tap = true;
            gestures.double_tap = true;
            gestures.double_tap_ms = settings_store::current().double_tap_ms;

            check(input::configure_gestures(gestures), "gestures");

            // Consume the touch that wakes the display.
            check(input::set_wake_touch_policy(input::WakeTouchPolicy::Consume), "wake touch policy");

            check(input::set_source_enabled(input::Source::Touch, true), "touch source");
            check(input::set_source_enabled(input::Source::Boot, true), "BOOT source");

            // Short POWER remains disabled. Mandatory long-key confirmation hints
            // are independent of this ordinary input gate.
            check(input::set_source_enabled(input::Source::Power, false), "POWER source");

            check(input::set_activity_handler(on_activity), "activity observer");
            check(display::set_transition_handler(on_display_transition), "display observer");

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
                check(events::subscribe(type), "event subscription");
            }

            boot_sequence = hardware::buttons::get_status().boot.press_sequence;

            confirmation_sequence = power_service::get_status().confirmation_sequence;

            const auto loaded = load_settings();
            if(loaded == ESP_OK){
                ESP_LOGI("WatchApp", "Application settings loaded");
            }else{
                if (loaded == ESP_ERR_NOT_FOUND) ESP_LOGI("WatchApp", "No saved application settings; using defaults");
                else check(loaded, "load application settings; using defaults");
                check(reset_settings(), "apply default settings");
            }

            // Start dark unless charging or pairing requires the display to wake.
            if(!update_watch_state(true)) check(navigation::show(SCREEN_ID_INFO), "initial selection");
        }

        bool policy::on_event(const UIEvent &event){
            switch(event.type()){
                // Battery and charger events.
                case EventType::BatteryStatusChanged:
                case EventType::ChargerConnected:
                case EventType::ChargerDisconnected:
                    update_watch_state(false);
                    reconcile_shutdown();
                    return false;

                // Events that require Bluetooth and battery state reconciliation.
                case EventType::BluetoothLinkChanged:
                case EventType::MeshCoreStateChanged:
                case EventType::Overflow:
                case EventType::PowerStatusChanged:
                case EventType::ShutdownConfirmation:
                    update_watch_state(true);
                    reconcile_shutdown();
                    return false; // Allow the visible screen to update its widgets as well.

                // Touchscreen gestures.
                case EventType::Tap:
                case EventType::DoubleTap:

                    // The shutdown page owns ordinary pointer gestures.
                    if(reconcile_shutdown()) return true;
                    // Pairing overrides ordinary navigation.
                    if(update_watch_state(true) || pairing) return true;

                    // Gestures are meaningful only on the fully visible page.
                    if(!display::get_status().requested_awake || navigation::visible() != page) return false;

                    // Tap on Charging: show Info.
                    if(page == SCREEN_ID_CHARGING){
                        show(SCREEN_ID_INFO);
                        return true;
                    }

                    // Double tap on Info: show Main.
                    if(page == SCREEN_ID_INFO && event.type() == EventType::DoubleTap){
                        show(SCREEN_ID_MAIN);
                        return true;
                    }

                    return false;

                default:
                    return false;
            }
        }

        void policy::dismiss_shutdown(){
            close_shutdown_prompt();
        }
        
        void policy::shutdown_action_changed(){
            arm_timeout();
        }

        bool policy::on_timer(TimerId id){
            if(id != inactivity_timer) return false;
            if(reconcile_shutdown()){
                if(!application::get_shutdown_screen().in_progress() && !held) close_shutdown_prompt(true);
                return true;
            }

            // Recheck the hardware context before changing the display state.
            if(!update_watch_state(true) && !pairing && !held && interactive()){
                const auto status = display::get_status();
                if(status.state == display::State::awake && status.requested_awake) sleep_or_charge();
            }

            return true;
        }
    }
}
