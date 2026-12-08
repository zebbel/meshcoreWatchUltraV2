#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace services::power_service {
    enum class Phase : uint8_t { idle, draining, quiescing, poweroff_wait, recovering, failed };
    // Display explanation, not an authorization token.
    enum class ShutdownPower : uint8_t { unavailable, checking, external, battery };
    struct Status {
        Phase phase=Phase::idle;
        uint32_t revision=0, transaction=0, confirmation_sequence=0;
        bool ui_suspend_requested=false;
        bool battery_only=false;
        esp_err_t error=ESP_OK, recovery_error=ESP_OK;
        uint32_t usb_connects=0, usb_disconnects=0, invalid_power_samples=0;
        ShutdownPower shutdown_power=ShutdownPower::unavailable;
    };
    void init(); // Main only, before Startup release
    void loop(); // Main only; no new task
    // Explicit, confirmed local action only (UI confirmation callback or
    // authenticated local companion poweroff command). Never from an ISR.
    // ESP_OK means accepted for processing, not successful power-off.
    esp_err_t request_shutdown();
    Status get_status();
    // UI owner acknowledges the exact transaction and applied display state.
    // Does not call LVGL or invoke Main synchronously.
    void report_ui(uint32_t transaction,bool suspended,esp_err_t result);
}
