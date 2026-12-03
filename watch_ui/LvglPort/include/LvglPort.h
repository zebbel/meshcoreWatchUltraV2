#pragma once

#include "esp_err.h"
#include "lvgl.h"
#include <stdint.h>

namespace watch_ui::lvgl_port {
    constexpr uint32_t buffer_rows = 50;
    struct Status {
        bool initialized = false;
        bool rendering = false;
        uint32_t buffer_bytes = 0;
        uint32_t successful_flushes = 0;
        uint32_t failed_flushes = 0;
        esp_err_t last_error = ESP_OK;
    };

    // Single task-context owner for all functions and all LVGL access. Main
    // initializes while the panel sleeps; 6.6 will hand ownership to WatchUI.
    // No task, timer handler or panel wake is started by init().
    esp_err_t init();
    Status get_status();
    lv_display_t *get_display();

    // The owner wakes the CO5300 blank before resume(); after selecting its
    // screen it must refresh_full() successfully before calling panel show().
    // suspend() is synchronous; call it before sleeping the panel.
    esp_err_t resume();
    void suspend();
    esp_err_t refresh_full();
    // Owner schedules the next invocation using next_ms (LV_NO_TIMER_READY is
    // allowed). No implicit wake, scheduling, touch mode or UI application.
    esp_err_t service(uint32_t &next_ms);
}
