#pragma once

#include "esp_err.h"
#include <stdint.h>

namespace hardware::cst9217 {
    enum class Mode : uint8_t { active, wake_only, sleeping };
    enum class State : uint8_t { uninitialized, ready, sleeping, fault };
    struct Status {
        State state = State::uninitialized;
        Mode mode = Mode::wake_only; // Applied only in ready/sleeping state.
        Mode requested_mode = Mode::wake_only;
        bool pressed = false; // Pointer sample valid only when ready and last_error == ESP_OK.
        uint16_t x = 0;
        uint16_t y = 0;
        uint16_t chip_id = 0;
        uint16_t native_width = 0;
        uint16_t native_height = 0;
        uint32_t firmware_version = 0;
        uint32_t revision = 0;
        uint32_t press_sequence = 0; // Boot-local, including wake-only presses.
        uint32_t dropped_events = 0;
        int64_t sampled_at_us = 0;
        esp_err_t last_error = ESP_OK;
        // Boot-local diagnostics; valid reports do not reset these counters.
        uint32_t invalid_reports = 0, io_failures = 0;
        uint32_t recovery_attempts = 0, successful_recoveries = 0;
    };

    // Main-only startup and loop; uses existing shared bus and scheduler.
    esp_err_t init();
    void loop();
    // Task-safe cached copy; no hardware I/O. Changes may coalesce.
    Status get_status();
    // Task-safe latest-wins mailbox, no I/O. ESP_OK means accepted, not applied.
    // active/wake_only both retain normal controller scanning; sleeping disables
    // touch IRQ/wake and requires reset on return. Faults recover automatically
    // using bounded retry delays; an explicit mode request retries immediately.
    // The future UI chooses modes and consumes the first wake contact itself.
    esp_err_t request_mode(Mode mode);
}
