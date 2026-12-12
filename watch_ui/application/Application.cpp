#include "Application.h"
#include "SettingsStore.h"
#include "StatusOverlay.h"
#include "Navigation.h"
#include "screens.h"
#include "screens/InfoScreen.h"
#include "screens/MainScreen.h"
#include "screens/ChargingScreen.h"
#include "screens/PairingScreen.h"
#include "screens/ShutdownScreen.h"
#include "esp_log.h"

namespace watch_ui::application {
    namespace {
        // Static lifetime is required by the screen registry.
        InfoScreen info_screen;
        MainScreen main_screen;
        ChargingScreen charging_screen;
        PairingScreen pairing_screen;
        ShutdownScreen shutdown_screen;
    }

    ShutdownScreen &get_shutdown_screen(){
        return shutdown_screen;
    }

    void init(){
        // Register all EEZ screens that participate in the application state machine.
        bool ok = true;
        ok &= navigation::register_screen(SCREEN_ID_INFO, objects.info, info_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_MAIN, objects.main, main_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_CHARGING, objects.charging, charging_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_PAIRING, objects.pairing, pairing_screen) == ESP_OK;
        ok &= navigation::register_screen(SCREEN_ID_SHUTDOWN, objects.shutdown, shutdown_screen) == ESP_OK;
        if (!ok) ESP_LOGE("WatchUI", "Screen registration failed");

        status_overlay::init();

        // The application controller decides whether startup stays dark, wakes to
        // charging, or is overridden by an active pairing flow.
        policy::init();
    }

    bool on_event(const UIEvent &event){
        status_overlay::on_event(event);
        return policy::on_event(event);
    }

    void on_timer(TimerId id){
        if(!settings_store::on_timer(id)) (void)policy::on_timer(id);
    }
}
