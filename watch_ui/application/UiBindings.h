#pragma once
#include <stdint.h>

namespace watch_ui::application::ui_bindings {
    struct BatteryInfo {
        bool valid = false, percentage_valid = false;
        uint8_t percentage = 0;
        bool charging = false, charger_connected = false;
    };
    // Non-sensitive summary. Read the actual PIN only in the pairing screen.
    struct BluetoothInfo {
        bool enabled = false, connected = false, authenticated = false, pairing_active = false;
    };
    struct GpsInfo {
        bool enabled = false;
        bool powered = false;
        bool fix = false;
        uint8_t satellites = 0;
    };
    BatteryInfo read_battery_info();
    BluetoothInfo read_bluetooth_info();
    GpsInfo read_gps_info();
    void refresh_status_overlay();
    void refresh_clock();
    void refresh_charging_screen();
    void refresh_pairing_screen();
    void clear_pairing_screen();
}
