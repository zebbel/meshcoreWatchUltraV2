#include "Application.h"
#include "DailySteps.h"
#include "Display.h"
#include "SettingsStore.h"
#include "StatusOverlay.h"
#include "Navigation.h"
#include "screens.h"
#include "screens/InfoScreen.h"
#include "screens/MainScreen.h"
#include "screens/ActivityScreen.h"
#include "screens/settings/SettingsScreen.h"
#include "screens/settings/SettingsDisplayScreen.h"
#include "screens/settings/SettingsInputScreen.h"
#include "screens/settings/SettingsGpsScreen.h"
#include "screens/settings/SettingsUsbScreen.h"
#include "screens/GPSScreen.h"
#include "screens/SleepScreen.h"
#include "screens/SleepGuardScreen.h"
#include "screens/ChargingScreen.h"
#include "screens/PairingScreen.h"
#include "screens/ShutdownScreen.h"
#include "esp_log.h"

namespace watch_ui::application {
    namespace {
        // Static lifetime is required by the screen registry.
        InfoScreen info_screen;
        MainScreen main_screen;
        ActivityScreen activity_screen;
        SettingsScreen settings_screen;
        SettingsDisplayScreen settings_display_screen;
        SettingsInputScreen settings_input_screen;
        SettingsGpsScreen settings_gps_screen;
        SettingsUsbScreen settings_usb_screen;
        GPSScreen gps_screen;
        SleepScreen sleep_screen;
        SleepGuardScreen sleep_guard_screen;
        ChargingScreen charging_screen;
        PairingScreen pairing_screen;
        ShutdownScreen shutdown_screen;
    }

    void init(){
        // Register all EEZ screens that participate in the application state machine.
        bool ok = true;
        ok &= navigation::register_screen(SCREEN_ID_INFO, objects.info, info_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_MAIN, objects.main, main_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_ACTIVITY, objects.activity, activity_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_SETTINGS, objects.settings, settings_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_SETTINGS_DISPLAY, objects.settings_display, settings_display_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_SETTINGS_INPUT, objects.settings_input, settings_input_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_SETTINGS_GPS, objects.settings_gps, settings_gps_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_SETTINGS_USB, objects.settings_usb, settings_usb_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_GPS, objects.gps, gps_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_SLEEP, objects.sleep, sleep_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_SLEEP_GUARDS, objects.sleep_guards, sleep_guard_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_CHARGING, objects.charging, charging_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_PAIRING, objects.pairing, pairing_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_SHUTDOWN, objects.shutdown, shutdown_screen) == ESP_OK;
        if (!ok) ESP_LOGE("WatchUI", "Screen registration failed");

        status_overlay::init();
        events::subscribe(EventType::MotionStatusChanged);
        daily_steps::update();

        // The application controller decides whether startup stays dark, wakes to
        // charging, or is overridden by an active pairing flow.
        controller::init();
    }

    bool on_event(const UIEvent &event){
        // Keep the global motion subscription to wake the existing owner pass.
        // Normally its activity handler reconciles steps; in headless fault
        // mode the framework dispatches events but skips that handler.
        if((event.type() == EventType::MotionStatusChanged || event.type() == EventType::Overflow) &&
           display::get_status().state == display::State::fault)
            daily_steps::update();
        status_overlay::on_event(event);
        // return true prevents the screen on_event() call
        return controller::on_event(event);
    }

    void on_timer(TimerId id){
        if(!settings_store::on_timer(id)) (void)controller::on_timer(id);
    }
}
