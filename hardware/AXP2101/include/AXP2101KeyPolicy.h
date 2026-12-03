#pragma once
#include "esp_err.h"
#include <stdint.h>
namespace hardware::axp2101::detail {
// Datasheet v1.0 sections 6.13.2.19 and 6.13.2.24.
// Preserve ONLEVEL and thermal/voltage protections. Set timing before enabling
// emergency cutoff; use the driver's masked, read-back-verified RMW helper.
template<class Update> esp_err_t configure_key_policy(Update update) {
    auto e=update(uint8_t(0x27),uint8_t(0x3c),uint8_t(0x2c)); // 2s IRQ, 10s cutoff
    if(e==ESP_OK)e=update(uint8_t(0x22),uint8_t(0x03),uint8_t(0x02)); // enabled, OFF not restart
    return e;
}
}
