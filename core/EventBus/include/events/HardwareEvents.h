#pragma once

#include <stdint.h>

namespace events {
    enum class ButtonId : uint8_t { boot, power };
    struct ButtonPressed { ButtonId button; };
    struct ButtonReleased { ButtonId button; };
    struct TouchPressed { uint16_t x, y; };
    struct TouchMoved { uint16_t x, y; };
    struct TouchReleased { uint16_t x, y; };
    struct WristTilt {};
    struct ChargerConnected {};
    struct ChargerDisconnected {};
    struct PowerKeyShortPressed {};
    struct ButtonLongPressed { ButtonId button; }; // POWER hardware classification
    struct BootLongPressed {}; // derived BOOT classification; never PMU confirmation
    struct ButtonShortPressed { ButtonId button; }; // derived BOOT only
    struct MotionStatusChanged { uint32_t revision; };
    // Logical link state captured under Bluetooth's data mutex. No PIN,
    // credentials, addresses or borrowed pointers. Best-effort notification.
    struct BluetoothLinkChanged {
        uint32_t connection_generation = 0;
        bool connected = false, authenticated = false, pairing_available = false;
    };
}
