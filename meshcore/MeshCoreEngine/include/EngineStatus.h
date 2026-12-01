#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace meshcore {
    // Sanitized engine and volatile messaging statistics.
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
        uint32_t messages_received=0,message_duplicates=0,messages_rejected=0;
        uint32_t messages_queued=0,messages_sent=0,messages_failed=0,acks_matched=0,ack_timeouts=0;
        size_t inbox_count=0,inbox_capacity=0;
        uint32_t inbox_evictions=0,inbox_unsynced_evictions=0,confirmation_dropped=0;
        size_t pool_capacity = 0, pool_free = 0, pool_high_water = 0;
    };
}
