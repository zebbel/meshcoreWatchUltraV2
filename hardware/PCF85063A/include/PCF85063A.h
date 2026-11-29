#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace hardware::rtc {
    constexpr uint32_t min_utc = 946684800U; // 2000-01-01
    constexpr uint32_t max_utc = 4102444799U; // 2099-12-31
    struct Status {
        bool oscillator_stopped = false; // OS flag: oscillator has stopped
        bool clock_stopped = false; // STOP control bit
        bool calendar_valid = false; // valid encoding and running clock
    };
    // Task context only, after Board initialization. TimeService owns lifecycle.
    // init is non-destructive; invalid time does not prevent initialization.
    esp_err_t init();
    esp_err_t shutdown(); // unregister only; does not stop oscillator
    bool is_available(); // registered and successfully probed at init; no I2C
    esp_err_t get_status(Status &status);
    // Outputs unchanged on error. UTC only, no timezone dependence.
    esp_err_t read_utc(uint32_t &unix_seconds);
    esp_err_t write_utc(uint32_t unix_seconds);
}
