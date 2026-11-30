#pragma once
#include "esp_err.h"
#include "RadioConfig.h"
#include <stdint.h>
#include <stddef.h>

namespace meshcore {
    enum class State : uint8_t { off, waiting_for_startup, initializing, ready, fault };
    struct Status {
        State state = State::off;
        esp_err_t last_error = ESP_OK;
        size_t commands_pending = 0;
        uint32_t commands_accepted = 0, commands_processed = 0, commands_rejected = 0;
        uint32_t stack_high_watermark_bytes = 0;
        bool ready_event_queued = false;
    };
    // Main-only initialization; no wait for the worker. loop does not run protocol work.
    void init();
    void loop();
    // Task-safe bounded copies. Ready means task infrastructure, not radio/network readiness.
    Status get_status();
    bool is_ready();
    // Queue acceptance only. Check RadioStatus.operation_revision/result after execution.
    esp_err_t configure_radio(const RadioConfig &config);
    esp_err_t start_radio();
    esp_err_t stop_radio();
    esp_err_t restart_radio();
    RadioStatus get_radio_status();
    // Returns false if no profile is currently applied to hardware.
    bool get_radio_config(RadioConfig &config);
    // Publishes events::MeshCoreReady (events/MeshCoreEvents.h) once from the worker
    // after Startup release and initialization. EventBus dispatches in Main; on overflow
    // the persistent state remains authoritative. No ISR publication or automatic retry.
}
