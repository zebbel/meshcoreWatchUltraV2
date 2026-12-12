#pragma once
#include <stdint.h>

namespace watch_ui::application::ui_bindings {
    struct BatteryInfo {
        bool valid = false, percentage_valid = false;
        uint8_t percentage = 0;
        bool charging = false, charger_connected = false;
    };
    
    BatteryInfo read_battery_info();
    void refresh_clock();
    void refresh_charging_screen();
    void refresh_pairing_screen();
    void clear_pairing_screen();
}
