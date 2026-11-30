#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace meshcore {
    struct CompanionPosition {
        bool valid=false, altitude_valid=false;
        int32_t latitude_e6=0, longitude_e6=0, altitude_mm=0;
    };
    // Services binds these callbacks before Startup release. No dependency from
    // MeshCore on Services; no callback calls back into the owner synchronously.
    struct CompanionPlatform {
        esp_err_t (*read_utc)(uint32_t &seconds) = nullptr;
        esp_err_t (*request_time)(uint32_t seconds, uint32_t &ticket) = nullptr;
        bool (*time_result)(uint32_t ticket, esp_err_t &result) = nullptr;
        uint16_t (*battery_mv)() = nullptr;
        CompanionPosition (*position)() = nullptr;
        bool (*temperature_c)(float &) = nullptr;
    };
}
