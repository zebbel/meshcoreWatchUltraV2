#pragma once
#include "UIEvents.h"

#define COLOR_DISABLED 0x808080
#define COLOR_SEARCHING 0xFFB74D
#define COLOR_FIXED 0x4ADE80

namespace watch_ui::application::status_overlay{
    struct BluetoothInfo {
        bool enabled = false, connected = false, authenticated = false, pairing_active = false;
    };
    struct GpsInfo {
        bool enabled = false;
        bool powered = false;
        bool fix = false;
        uint8_t satellites = 0;
    };

    void init();
    void refresh();
    void on_event(const UIEvent &event);
    void set_visible(bool visible);
    BluetoothInfo read_bluetooth_info();
}
