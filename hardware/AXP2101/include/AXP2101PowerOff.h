#pragma once
#include "esp_err.h"
#include <cstdint>
namespace hardware::axp2101::detail {
// AXP2101 common configuration 0x10 bit 0 requests soft power-off.
// Preserve all other configuration bits; avoid a readback after the request
// because the CPU and I2C supply may already have gone away.
template<class Read,class Write>
esp_err_t request_power_off(Read read,Write write){
    uint8_t value=0;const auto e=read(uint8_t(0x10),&value,1);
    if(e!=ESP_OK)return e;
    return write(uint8_t(0x10),uint8_t(value|1));
}
}
