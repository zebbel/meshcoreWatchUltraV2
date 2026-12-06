#pragma once

#include "sdkconfig.h"

namespace hardware::axp2101 { struct BatteryState; }

namespace hardware::power_diagnostics {
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
    // Main only, before Startup. Failure to register leaves normal PM intact.
    void init();
    // Main only, after the existing PMU/VBUS safety guard has been updated.
    // Normal charger indication bounds the diagnostic session independently of
    // the conservative VBUS guard. Native host permits manual reports even with unknown PMU state.
    void observe_power(const axp2101::BatteryState &power, bool usb_host_connected);
#else
    inline void init() {}
    inline void observe_power(const axp2101::BatteryState &, bool) {}
#endif
}
