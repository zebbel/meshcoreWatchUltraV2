#include "hardware.h"
#include "System.h"
#include "NVS.h"
#include "Board.h"
#include "AXP2101.h"
#include "XL9555.h"
#include "Startup.h"

#include "esp_log.h"

namespace hardware {
    namespace {
        void update_usb_sleep_policy(){
            const auto power = axp2101::get_battery_state();
            system::update_usb_power(power.valid, power.charger_connected);
        }
    }

    void init(){
        system::init();
        nvs::init();
        board::init();
        axp2101::init();
        update_usb_sleep_policy();
        xl9555::init();
        ESP_LOGI("hardware", "Foundation initialized");
    }

    void loop(){
        if(!startup::is_ready()) return;
        axp2101::loop();
        update_usb_sleep_policy();
    }
}
