#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace hardware::co5300 {
    constexpr int width = 410;
    constexpr int height = 502;
    constexpr uint8_t default_brightness = 40;

    enum class State : uint8_t { uninitialized, sleeping, awake, fault };
    struct Status {
        State state = State::uninitialized;
        // Commanded state, not an optical or panel readback measurement.
        bool visible = false;
        uint8_t brightness_percent = default_brightness;
        esp_err_t last_error = ESP_OK;
    };

    // Exclusive task-context owner. Main initializes before Startup; later the
    // WatchUI task owns all calls, including status. No ISR or concurrent calls.
    // Initializes in controller sleep with ALDO2 retained. On fault, init() is
    // an explicit recovery attempt; no automatic retry or periodic work.
    esp_err_t init();
    Status get_status();
    // Wake the controller, but keep the display blank until show() is called.
    esp_err_t wake();
    // Caller has redrawn the desired frame before making it visible.
    esp_err_t show();
    esp_err_t sleep();
    // 0..100; while asleep/blank, only update the desired brightness.
    esp_err_t set_brightness(uint8_t percent);

    // Native RGB565 words (0xf800 red, 0x07e0 green, 0x001f blue), tightly packed.
    // Half-open coordinates; portrait panel quirk: x_start must be 0; x_end,
    // y_start and y_end must be even. Full-width even-height strips recommended.
    // Synchronous, owner-only. Caller buffer can be reused on return, even on
    // failure: DMA uses driver-owned scratch, not the caller's source.
    // Requires awake state; may draw while blank. No automatic display wake.
    esp_err_t draw_rgb565(int x_start, int y_start, int x_end, int y_end,
                         const uint16_t *pixels, size_t pixel_count);
}
