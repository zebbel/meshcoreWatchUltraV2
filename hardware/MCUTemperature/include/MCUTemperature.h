#pragma once
#include "esp_err.h"

namespace hardware::mcu_temperature {
    // Single task-context consumer (currently MeshCore via Services). One on-demand
    // conversion; no persistent enabled sensor. Do not call concurrently or from ISR.
    esp_err_t read_celsius(float &out);
}
