#pragma once

namespace hardware::system {
    void init();
    // Main only, after init. Consume the cached PMU sleep decision; no I/O.
    void update_usb_power(bool valid, bool connected);
    // Main only. A host connection is NOT a VBUS/charger indication.
    // Consume a coalesced connection change, including the latest cached state.
    bool consume_usb_host_change(bool &connected);
    bool usb_host_connected(); // Main-only cached host state; no I/O.
}
