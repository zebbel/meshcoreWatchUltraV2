#pragma once
#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>

namespace meshcore {
    enum class CompanionOperation : uint8_t { none, start, stop };
    struct CompanionStatus {
        bool active = false, advertising = false, connected = false;
        bool authenticated = false, ready = false;
        bool protocol_blocked = false, hardware_fault = false;
        uint16_t mtu = 23;
        uint32_t connection_generation = 0, session_generation = 0;
        uint32_t frames_received = 0, responses_queued = 0, responses_failed = 0;
        uint32_t transport_tx_failed = 0, transport_tx_submitted = 0;
        esp_err_t last_error = ESP_OK, operation_result = ESP_OK;
        CompanionOperation last_operation = CompanionOperation::none;
        uint32_t operation_revision = 0;
        // Host-submission evidence, not acknowledgement by the phone app.
        uint32_t sync_submitted=0,sync_marked=0,sync_missing=0,sync_aborted=0;
        uint32_t waiting_submitted=0,data_push_dropped=0;
    };
}
