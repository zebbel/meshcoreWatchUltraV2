#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace meshcore::power {
    enum class Phase : uint8_t { idle, draining, quiescent, failed };
    struct Status {
        Phase phase = Phase::idle;
        esp_err_t error = ESP_OK;
        esp_err_t recovery_error = ESP_OK;
    };
    // Main-only coordinator requests. Begin freezes new application admission;
    // accepted commands and native radio work drain on the existing owner.
    esp_err_t begin(int64_t deadline_us);
    // Asynchronous; restore previously active radio/companion if stopped.
    void cancel(esp_err_t reason);
    Status get_status();
}
