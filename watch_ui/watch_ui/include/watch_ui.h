#pragma once

#include "esp_err.h"
#include "Display.h"
#include "Timer.h"
#include "Input.h"
#include <stdint.h>

namespace watch_ui {
    // Main-only startup and existing loop; no LVGL or panel I/O from Main
    // after the task starts. Loop forwards changed cached hardware snapshots.
    void init();
    void loop();
    bool is_owner_task(); // Task context; false until the owner handle exists.

    namespace eez {
        // Owner-only deferred binding refresh, coalesced until awake.
        // No periodic ui_tick; LVGL scheduling remains independent.
        esp_err_t request_refresh();
    }

}

// Compatibility for existing application callers. Framework mechanisms do
// not use this application-owned schema.
#include "WatchSettings.h"
