#pragma once

#include "esp_err.h"
#include <stdint.h>

namespace services::usb_storage_service {
    enum class Phase : uint8_t { serial, preparing, starting, storage, stopping, resuming, fault, saving_settings };

    struct Status {
        Phase phase = Phase::serial;
        uint32_t revision = 0;
        uint32_t settings_request = 0; // Nonzero only while awaiting WatchUI preparation.
        bool auto_enabled = false;
        bool host_connected = false; // Latest selected controller's host observation.
        bool can_start = false;
        bool enumerated = false; // Host configured MSC; bus suspend is not removal.
        bool serial_mode = true; // Internal PHY routed to Serial/JTAG, not proof of PC enumeration.
        bool raw_owned = false; // Last completed transport operation's ownership snapshot.
        bool unexpected_disconnect = false;
        bool retry_available = false;
        esp_err_t error = ESP_OK, recovery_error = ESP_OK, io_error = ESP_OK;
    };

    void init(); // Main before Startup release.
    void loop(); // Main only, after PowerService.

    // Task-safe mailbox. ESP_OK means accepted; inspect Status for completion.
    esp_err_t request_start();
    // PC must be safely ejected first. Also cancels preparation or retries a
    // recoverable fault after checking the card on the PC.
    esp_err_t request_stop();
    // Default false. Apply persisted preferences only after loading them.
    // Changing the policy does not stop an active storage session.
    void set_auto_enabled(bool enabled);
    // WatchUI acknowledges the exact request after saving and releasing its SD access.
    esp_err_t report_settings_saved(uint32_t request, esp_err_t result);
    Status get_status();
}
