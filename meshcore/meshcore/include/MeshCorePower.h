#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace meshcore::power {
    enum class Phase : uint8_t { idle, draining, quiescent, failed, resuming };
    enum class Purpose : uint8_t { none, shutdown, usb_storage };
    struct Status {
        Phase phase = Phase::idle;
        esp_err_t error = ESP_OK;
        esp_err_t recovery_error = ESP_OK;
        Purpose purpose = Purpose::none;
    };
    // Main-only coordinator requests. Begin freezes new application admission;
    // accepted commands and native radio work drain on the existing owner.
    esp_err_t begin(int64_t deadline_us);
    // Shutdown only. Asynchronous cancellation and restoration.
    void cancel(esp_err_t reason);
    // Main-only reversible preparation, mutually exclusive with shutdown.
    // Wait for USB purpose + quiescent before taking raw SD ownership.
    esp_err_t suspend_for_usb(int64_t deadline_us);
    // Main only. Cancels a pending USB drain, or requests resume after raw
    // ownership and all USB I/O have been released. ESP_OK means accepted.
    // Card verification failure keeps USB purpose quiescent; retry explicitly.
    esp_err_t resume_from_usb();
    // Task-safe snapshots. Active includes draining, quiescent and resuming.
    bool usb_storage_active();
    Status get_status();
}
