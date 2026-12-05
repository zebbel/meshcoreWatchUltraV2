#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace hardware::co5300 {
    constexpr int width = 410;
    constexpr int height = 502;
    constexpr uint8_t default_brightness = 40;
    constexpr int transfer_rows = 50;

    // Stage 8.15: experimental dedicated display QSPI clock. 40 MHz is the
    // hardware-verified rollback. This setting also applies to panel commands.
    // Requested rate; the LCD IO API does not expose actual SCLK readback.
    constexpr unsigned qspi_clock_hz = 80000000;
    static_assert(qspi_clock_hz > 0 && qspi_clock_hz <= 80000000,
                  "Display QSPI clock must be within the ESP32-S3 master range");

    // A/B options: false restores Stage 8.11 byte order; direct DMA is
    // experimental and deliberately opt-in (requires ESP-IDF 6.1+).
    constexpr bool render_swapped_rgb565 = true;
    constexpr bool enable_direct_psram_dma = false;
    // Stage 8.14: TE edges verified on hardware; keep enabled for the
    // Stage 8.15 clock experiment. TE is not an atomic frame swap.
    constexpr bool enable_te_sync = true;
    constexpr size_t direct_dma_alignment = 64;
    enum class PixelOrder : uint8_t { native, wire };

    enum class State : uint8_t { uninitialized, sleeping, awake, fault };
    struct Status {
        State state = State::uninitialized;
        // Commanded state, not an optical or panel readback measurement.
        bool visible = false;
        uint8_t brightness_percent = default_brightness;
        esp_err_t last_error = ESP_OK;
    };

    // Monotonic owner-only counters. Inflight time includes overlap with rendering;
    // wait_us is the actual time blocked in the SDK drain, not wire time.
    struct TransferStats {
        uint64_t submitted = 0;
        uint64_t bytes = 0;
        uint64_t conversion_us = 0; // Byte swap only (8.12+).
        uint64_t copy_us = 0;
        uint64_t direct_bytes = 0;
        uint64_t submit_us = 0;
        uint64_t wait_us = 0;
        uint64_t inflight_us = 0;
        uint64_t te_wait_us = 0; // Includes bounded wait before first submission.
        uint64_t te_edges = 0;
        uint64_t te_timeouts = 0;
    };
    TransferStats get_transfer_stats();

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

    // Submit one region of at most width*transfer_rows pixels. The caller's
    // pixels are copied before return; private scratch remains owned by DMA.
    // Only one pending transfer is permitted. Call wait_draw() before another
    // async draw. Sleep, show, and visible brightness changes also drain safely.
    esp_err_t draw_rgb565_async(int x_start, int y_start, int x_end, int y_end,
                               const uint16_t *pixels, size_t pixel_count, PixelOrder order = PixelOrder::native);
    esp_err_t wait_draw();

    // Native RGB565 words (0xf800 red, 0x07e0 green, 0x001f blue), tightly packed.
    // Half-open coordinates; portrait panel quirk: x_start must be 0; x_end,
    // y_start and y_end must be even. Full-width even-height strips recommended.
    // Synchronous, owner-only. Caller buffer can be reused on return, even on
    // failure: DMA uses driver-owned scratch, not the caller's source.
    // Requires awake state; may draw while blank. No automatic display wake.
    esp_err_t draw_rgb565(int x_start, int y_start, int x_end, int y_end,
                         const uint16_t *pixels, size_t pixel_count, PixelOrder order = PixelOrder::native);

    // Full-frame wire-order source in long-lived PSRAM, owned by LvglPort.
    // Aligned regions may be sent directly; remaining pixels use scratch.
    // On an undrained fault the source MUST remain allocated and unchanged
    // until explicit driver recovery drains DMA; no automatic retry.
    esp_err_t draw_wire_frame(const uint16_t *pixels, size_t pixel_count);
}
