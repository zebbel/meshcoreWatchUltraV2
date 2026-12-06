#include "hardware.h"
#include "System.h"
#include "NVS.h"
#include "Board.h"
#include "AXP2101.h"
#include "XL9555.h"
#include "CO5300.h"
#include "CST9217.h"
#include "Buttons.h"
#include "BHI260AP.h"
#include "Startup.h"
#include "PowerDiagnostics.h"

#include "esp_log.h"

namespace hardware {
    namespace {
        void update_usb_sleep_policy(bool observe = false, bool usb_host_connected = false){
            const auto power = axp2101::get_battery_state();
            // Safety guard is deliberately independent of the display charger policy.
            system::update_usb_power(power.valid, power.sleep_guard_required);
            axp2101::record_applied_sleep_guard(!power.valid || power.sleep_guard_required);
            if(observe) power_diagnostics::observe_power(power, usb_host_connected);
        }
    }

    void init(){
        system::init();
        nvs::init();
        board::init();
        bool usb_host_connected = false;
        system::consume_usb_host_change(usb_host_connected);
        axp2101::init(usb_host_connected);
        update_usb_sleep_policy();
        xl9555::init();
        // Initialize the optional panel into sleep, before a future WatchUI
        // task takes ownership. Never prevent headless MeshCore on LCD failure.
        const auto display_error = co5300::init();
        if(display_error != ESP_OK) ESP_LOGW("hardware", "Display unavailable: %s; continuing headless", esp_err_to_name(display_error));
        const auto touch_error = cst9217::init();
        if(touch_error != ESP_OK) ESP_LOGW("hardware", "Touch unavailable: %s; continuing", esp_err_to_name(touch_error));
        const auto button_error = buttons::init();
        if(button_error != ESP_OK) ESP_LOGW("hardware", "BOOT unavailable: %s; continuing", esp_err_to_name(button_error));
        const auto motion_error = bhi260ap::init();
        if(motion_error != ESP_OK) ESP_LOGW("hardware", "Motion sensor unavailable: %s; continuing", esp_err_to_name(motion_error));
        power_diagnostics::init();
        ESP_LOGI("hardware", "Foundation initialized");
    }

    void loop(){
        if(!startup::is_ready()) return;
        bool usb_host_connected = false;
        if(system::consume_usb_host_change(usb_host_connected))
            axp2101::request_usb_refresh(usb_host_connected);
        axp2101::loop();
        buttons::loop();
        cst9217::loop();
        bhi260ap::loop();
        update_usb_sleep_policy(true, usb_host_connected);
    }
}
