
#include "Application.h"
#include "Navigation.h"
#include "screens.h"
#include "Buttons.h"
#include "UiBindings.h"
#include "watch_ui.h"
#include "esp_log.h"
#include "PowerService.h"
#include "screens/ShutdownScreen.h"
#include <initializer_list>

namespace watch_ui {

    // Private application variables and helper functions.
    namespace {

        // Constants
        constexpr TimerId inactivity_timer = 0;

        // Application state
        navigation::ScreenId page = SCREEN_ID_INFO;
        bool charging = false;
        bool plugged = false;
        bool power_known = false;
        bool pairing = false;
        bool held = false;
        uint32_t boot_sequence = 0;
        namespace power_service = services::power_service;
        uint32_t confirmation_sequence = 0;
        navigation::ScreenId return_page = SCREEN_ID_INFO;
        bool return_awake = false;
        constexpr uint32_t shutdown_prompt_timeout_ms = 30000;
        void close_shutdown_prompt(bool timed_out = false);
        void arm_timeout();
        bool update_watch_state(bool read_link);

        // Application settings from WatchSettings.h.
        Settings settings{};

        // Helper for logging API errors.
        void check(esp_err_t err, const char *operation) {
            if(err != ESP_OK) ESP_LOGW("WatchApp", "%s: %s", operation, esp_err_to_name(err));
        }

        // Identifies pages that have an inactivity timeout.
        bool interactive(){
            return page == SCREEN_ID_INFO || page == SCREEN_ID_MAIN;
        }

        // Stops the inactivity timer if it is currently running.
        void cancel_timeout(){
            if(timer::is_running(inactivity_timer)) check(timer::stop(inactivity_timer), "stop timeout");
        }

        // Starts the inactivity timer if the current application state requires one.
        void arm_timeout(){
            cancel_timeout();
            if(held || !display::is_awake() || !display::get_status().requested_awake || application::shutdown_screen().in_progress()) return;
            if(application::shutdown_screen().active()){
                check(timer::start(inactivity_timer, shutdown_prompt_timeout_ms, false, TimerMode::DisplayAwake), "shutdown prompt timeout");
                return;
            }
            if(!interactive() || pairing) return;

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
            auto &screen = application::shutdown_screen();
            if(!screen.active() || screen.in_progress()) return;
            update_watch_state(true); // cache current charging/pairing before exit
            const auto next = pairing ? SCREEN_ID_PAIRING : charging ? SCREEN_ID_CHARGING :
                return_page == SCREEN_ID_MAIN ? SCREEN_ID_MAIN : SCREEN_ID_INFO;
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
            if(awake){ check(display::wake(), "restore display"); arm_timeout(); }
            else { cancel_timeout(); check(display::sleep(), "restore sleeping display"); }
        }
        void open_shutdown_prompt(const power_service::Status &status){
            auto &screen = application::shutdown_screen();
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
            auto &screen = application::shutdown_screen();
            if(status.confirmation_sequence != confirmation_sequence){
                confirmation_sequence = status.confirmation_sequence;
                open_shutdown_prompt(status);
            }
            const bool was_requested = screen.in_progress();
            screen.refresh(status);
            if(screen.active() && screen.failed()){
                const auto display_status = display::get_status();
                if(!display_status.shutdown_held && !display_status.requested_awake)
                    check(display::wake(), "show shutdown failure");
                if(was_requested) arm_timeout();
            }
            return screen.active();
        }

        /*
        Apply application settings to the framework.
        Called only during initialization or when set_settings() is explicitly called.
        Store each hardware-related setting after the corresponding request is accepted.
        */
        esp_err_t apply_settings(const Settings &next){

            // Display brightness
            auto err = display::set_brightness(next.brightness_percent);
            if(err != ESP_OK){
                check(err, "brightness");
                return err;
            }
            settings.brightness_percent = next.brightness_percent;

            // Touch wake
            err = input::set_touch_wake_enabled(next.touch_wake);
            if(err != ESP_OK){
                check(err, "touch wake");
                return err;
            }
            settings.touch_wake = next.touch_wake;

            // Wrist wake
            err = input::set_source_enabled(input::Source::Wrist, next.wrist_wake);
            if(err != ESP_OK){
                check(err, "wrist wake");
                return err;
            }
            settings.wrist_wake = next.wrist_wake;

            // Timeouts are managed by the application, not by the framework.
            settings.inactivity_ms = next.inactivity_ms;
            settings.main_timeout_ms = next.main_timeout_ms;

            return ESP_OK;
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

            // Read cached battery information.
            const auto b = application::ui_bindings::read_battery_info();
            if(b.valid){
                charging = b.charging;
                plugged = b.charger_connected;
                power_known = true;
            }

            // Read Bluetooth pairing status if requested.
            if(read_link) pairing = application::ui_bindings::read_bluetooth_info().pairing_active;

            // While the explicit shutdown page is active, update snapshots
            // without replacing it with a charging or pairing page.
            if(application::shutdown_screen().active()) return false;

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

            // No relevant state transition.
            return false;
        }

        // Called by the framework when the actual display state changes.
        void on_display_transition(const display::Status &s){
            if(s.state == display::State::awake){
                arm_timeout();
            }
            else{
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
                if(boot_press && !application::shutdown_screen().in_progress()) close_shutdown_prompt();
                else if(!application::shutdown_screen().in_progress()){
                    if(held) cancel_timeout();
                    else if(was_held || in.touch_activity) arm_timeout();
                }
                return;
            }
            if(changed || pairing) return;

            const auto status = display::get_status();

            // BOOT button behavior.
            if(boot_press){
                if(!status.requested_awake) show(SCREEN_ID_MAIN);
                else if(page == SCREEN_ID_CHARGING) show(SCREEN_ID_MAIN);
                else if(interactive()) sleep_or_charge();

                // Same-pass wrist or touch activity cannot undo the BOOT action.
                return;
            }

            // Wake the sleeping display.
            if(!status.requested_awake){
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

    /*
    Public application settings interface.
    */

    // Return the current application settings.
    Settings get_settings(){
        return settings;
    }

    // Validate and apply new application settings.
    esp_err_t set_settings(const Settings &next){

        // Settings may only be changed by the UI owner.
        if(!is_owner_task()) return ESP_ERR_INVALID_STATE;

        // Validate the new settings.
        if(!next.inactivity_ms || !next.main_timeout_ms || next.brightness_percent > 100) return ESP_ERR_INVALID_ARG;

        // Check whether the current page's timeout changes.
        const bool timeout_changed = page == SCREEN_ID_MAIN ? next.main_timeout_ms != settings.main_timeout_ms : next.inactivity_ms != settings.inactivity_ms;

        // Apply the settings immediately through the framework APIs.
        const auto err = apply_settings(next);
        if(err != ESP_OK) return err;

        // Restart the inactivity timer if necessary.
        if(timeout_changed && interactive()) arm_timeout();

        return ESP_OK;
    }

    /*
    Application entry points.
    */

    namespace application{

        // Initialize the application controller.
        void policy::init(){

            // Configure touchscreen gesture recognition.
            input::GestureSettings gestures{};
            gestures.tap = true;
            gestures.double_tap = true;
            gestures.double_tap_ms = 300;

            check(input::configure_gestures(gestures), "gestures");

            // Consume the touch that wakes the display.
            check(input::set_wake_touch_policy(input::WakeTouchPolicy::Consume), "wake touch policy");

            // Enable ordinary input sources.
            check(input::set_source_enabled(input::Source::Touch, true), "touch source");
            check(input::set_source_enabled(input::Source::Boot, true), "BOOT source");

            // Short POWER remains disabled. Mandatory long-key confirmation hints
            // are independent of this ordinary input gate.
            check(input::set_source_enabled(input::Source::Power, false), "POWER source");

            // Register the hardware activity and display transition callbacks.
            check(input::set_activity_handler(on_activity), "activity observer");
            check(display::set_transition_handler(on_display_transition), "display observer");

            // Subscribe to global application events.
            for(const auto type : {
                EventType::BatteryStatusChanged,
                EventType::ChargerConnected,
                EventType::ChargerDisconnected,
                EventType::BluetoothLinkChanged,
                EventType::MeshCoreStateChanged,
                EventType::Overflow,
                EventType::Tap,
                EventType::DoubleTap,
                EventType::PowerStatusChanged,
                EventType::ShutdownConfirmation
            }){
                check(events::subscribe(type), "event subscription");
            }

            // Initialize the BOOT press counter.
            boot_sequence = hardware::buttons::get_status().boot.press_sequence;

            confirmation_sequence = power_service::get_status().confirmation_sequence;

            // Apply the default application settings.
            apply_settings(settings);

            // Start dark unless charging or pairing requires the display to wake.
            if(!update_watch_state(true)) check(navigation::show(SCREEN_ID_INFO), "initial selection");
        }

        // Handle subscribed global application events.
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

        void policy::dismiss_shutdown(){ close_shutdown_prompt(); }
        void policy::shutdown_action_changed(){ arm_timeout(); }

        // Handle global application timer expirations.
        bool policy::on_timer(TimerId id){
            if(id != inactivity_timer) return false;
            if(reconcile_shutdown()){
                if(!application::shutdown_screen().in_progress() && !held) close_shutdown_prompt(true);
                return true;
            }

            // Recheck the hardware context before changing the display state.
            if(!update_watch_state(true) && !pairing && !held && interactive() && display::is_awake() && display::get_status().requested_awake) sleep_or_charge();

            return true;
        }
    }
}
