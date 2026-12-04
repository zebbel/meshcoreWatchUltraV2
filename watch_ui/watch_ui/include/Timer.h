#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace watch_ui {
    using TimerId = uint16_t;
    enum class TimerMode : uint8_t { Always, DisplayAwake, ScreenVisible };

    namespace timer {
        constexpr size_t capacity = 32;
        // Global application owner. IDs are local to an owner. Calls are
        // WatchUI-task-only after application initialization begins.
        // ScreenVisible is available through Screen member methods.
        // Starting an existing ID replaces its configuration and interval.
        esp_err_t start(TimerId id, uint32_t interval_ms, bool repeat = false,
                        TimerMode mode = TimerMode::DisplayAwake);
        // Stop frees a slot; restart requires a still-registered timer.
        // A one-shot is removed before invoking its owner callback.
        esp_err_t stop(TimerId id);
        esp_err_t restart(TimerId id);
        // Registered, including while suspended. False on wrong task.
        bool is_running(TimerId id);
    }
}
