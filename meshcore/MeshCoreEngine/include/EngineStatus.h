#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace meshcore {
    // Sanitized snapshot. Live advertisements do not imply messaging readiness.
    struct EngineStatus {
        bool initialized = false;
        bool messaging_ready = false;
        bool advertisements_ready = false;
        esp_err_t last_error = ESP_OK;
        uint32_t dataset_revision = 0;
        size_t contact_count = 0, channel_count = 0;
        size_t psram_bytes = 0;
        uint32_t valid_rx = 0, malformed_rx = 0, duplicate_rx = 0;
        uint32_t pool_exhaustions = 0, pool_invalid_operations = 0;
        uint32_t blocked_tx = 0;
        uint32_t adverts_accepted=0, adverts_rejected=0, adverts_queued=0, adverts_sent=0, adverts_failed=0;
        uint32_t discovery_dropped=0;
        size_t advert_paths=0;
        size_t pool_capacity = 0, pool_free = 0, pool_high_water = 0;
    };
}
