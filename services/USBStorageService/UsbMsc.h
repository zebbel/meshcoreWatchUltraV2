#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace services::usb_storage_service::transport {
    enum class Job : uint8_t { start, stop };
    struct Result {
        esp_err_t error = ESP_OK;
        bool serial_mode = true, raw_owned = false, retryable = true;
    };
    // Only the transition worker calls start/stop. A single job is in flight.
    Result start(uint32_t expected_serial);
    Result stop();
    // Task-safe observations; no I/O.
    bool enumerated();
    bool ever_enumerated();
    esp_err_t io_error();
}
