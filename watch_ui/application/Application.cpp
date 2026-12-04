#include "Application.h"
#include "Display.h"
#include "Navigation.h"
#include "screens.h"
#include "screens/MainScreen.h"
#include "screens/ChargingScreen.h"
#include "screens/PairingScreen.h"
#include "esp_log.h"
#include "Input.h"
#include "BHI260AP.h"
#include "Timer.h"

// User-owned application. The framework never automatically wakes the display.
namespace watch_ui::application {
    namespace {
        MainScreen main_screen;
        ChargingScreen charging_screen;
        PairingScreen pairing_screen;
    }
    void init() {
        if (navigation::register_screen(SCREEN_ID_MAIN, objects.main, main_screen) != ESP_OK ||
            navigation::register_screen(SCREEN_ID_CHARGING, objects.charging, charging_screen) != ESP_OK ||
            navigation::register_screen(SCREEN_ID_PAIRING, objects.pairing, pairing_screen) != ESP_OK)
            ESP_LOGE("WatchUI", "Screen registration failed");
        policy::init();
        // Preserve the current startup behavior. Remove this request to boot dark.
        display::wake();
    }
    bool on_event(const UIEvent &event) {
        // Subscribe to any EventType in init() to receive it here. The default
        // display policy still reconciles mandatory input snapshots, so it
        // does not need duplicate raw-edge subscriptions or extra wake-ups.
        (void)event;
        return false;
    }
    void on_timer(TimerId id)
    {
        if (policy::on_timer(id)) return;
    }
}
