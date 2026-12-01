#pragma once
#ifdef MESHCORE_VERIFY_LIVE_SYNC
#include "esp_err.h"
#include <stdint.h>
namespace meshcore::verification {
    struct LiveSyncResult { uint32_t revision=0; uint8_t step=0; esp_err_t result=ESP_OK; uint64_t message_id=0; };
    // Queue acceptance only. One request at a time; Main fixture is sole caller.
    esp_err_t inject_public_message(uint8_t step,int64_t deadline_us);
    LiveSyncResult live_sync_result();
}
#endif
