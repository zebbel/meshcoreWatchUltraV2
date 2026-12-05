#pragma once

#include "sdkconfig.h"

namespace hardware::power_diagnostics {
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
    // Main only, before Startup. Failure to register leaves normal PM intact.
    void init();
    // Main only, after the existing PMU/VBUS safety guard has been updated.
    // Normal charger indication bounds the diagnostic session independently of
    // the conservative VBUS guard. No new timer, hardware transaction or wake.
    void observe_power(bool valid, bool charger_connected, bool external_power_possible);
#else
    inline void init() {}
    inline void observe_power(bool, bool, bool) {}
#endif
}
