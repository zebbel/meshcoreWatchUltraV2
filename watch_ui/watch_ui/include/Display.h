#pragma once

#include "esp_err.h"
#include <stdint.h>

namespace watch_ui::display {
    enum class State : uint8_t {
        uninitialized, sleeping, waking, awake, sleeping_pending, fault
    };
    struct Status {
        State state = State::uninitialized; // Applied transition state; not a physical measurement.
        bool requested_awake = false;       // Latest ordinary target (forced shutdown overrides it).
        bool shutdown_held = false;
        uint8_t requested_brightness_percent = 0;
        uint8_t applied_brightness_percent = 0; // Driver's retained brightness setting, even asleep.
        esp_err_t last_error = ESP_OK;       // Latched display/initialization failure.
        uint32_t revision = 0;               // Changes on published request/status changes.
    };

    using TransitionHandler = void (*)(const Status &);
    // Optional single owner callback for applied state transitions, outside
    // locks. nullptr removes it; no immediate replay. Also observes forced
    // shutdown/fault transitions; ordinary commands remain interlocked.
    // Bounded/nonblocking; do not perform panel I/O. Register in app init.
    esp_err_t set_transition_handler(TransitionHandler handler);

    // Owner task only, after UI initialization. Deferred, latest-wins requests;
    // ESP_OK means accepted, not applied. Never re-enter LVGL from a callback.
    // Rejected during shutdown hold/pending suspension or after a display fault.
    esp_err_t wake();
    esp_err_t sleep();
    esp_err_t set_brightness(uint8_t percent); // 0..100

    // Task-safe cached copies/queries, including before UI startup; not ISR-safe.
    // True only after a successful complete-frame show, not during blank wake.
    Status get_status();
    bool is_awake();
}
