#pragma once

namespace hardware::system {
    void init();
    // Main only, after init. Consume the cached PMU power sample; no I/O.
    // Invalid samples retain/acquire protection until battery-only is confirmed.
    void update_usb_power(bool valid, bool connected);
}
