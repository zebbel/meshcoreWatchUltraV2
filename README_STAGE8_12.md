# MeshCore Watch Ultra — Stage 8.12

Baseline: `zebbel/meshcoreWatchUltraV2`, `main`, commit `e116c1791a4d6427e7d16091e9e5501e71d1c9e3`. All edited baseline files were matched against the GitHub blob SHA before editing. This ZIP is an incremental production-source overlay, not a complete firmware tree. No GitHub writes, release, generated EEZ changes, or test folders are included.

## Changes

- LVGL 9.5 renders directly in `LV_COLOR_FORMAT_RGB565_SWAPPED` by default. The software renderer already supports it in the committed `sdkconfig`. The transport copies wire-ready bytes without swapping again; native RGB565 callers remain supported.
- Full and partial render modes retain the previous validation, 240 MHz rendering lock, wake reuse, and DMA drain rules.
- Optional direct PSRAM DMA for aligned full frames on ESP-IDF 6.1+; 64-byte aligned draw buffers, 48-row direct strips, one 16-row direct strip, then a six-row copied tail. No direct path for partial/native buffers. Unaligned or non-PSRAM full frames use the scratch path.
- In direct mode the internal scratch allocation can shrink from 41,000 to 4,920 bytes (unless later copied drawing needs the larger buffer). No new task, QSPI speed change or panel blanking.
- Timing fields now separate copy and swap. `direct_bytes` counts completed direct transfers. The old `convert` combined both operations; compare it to `copy + convert` in Stage 8.12. `inflight<=` overlaps other fields, so do not sum it with them.

## Build and test

Extract into the verified Stage 8.11 repository root, then:

```sh
idf.py build
idf.py flash monitor
```

In `hardware/CO5300/include/CO5300.h` the default settings are:

```cpp
constexpr bool render_swapped_rgb565 = true;
constexpr bool enable_direct_psram_dma = false;
```

### A — default first: swapped rendering, scratch DMA

Expected boot: `Direct PSRAM DMA: off`, `LvglPort ... RGB565_SWAPPED ... mode=full`. Full frames should show `convert=0`, `direct_bytes=0`, `transfers=21`, `bytes=411640`. Copy time will remain. Verify normal colors (white, red, green, blue, icons, logo, charging arc), compare `before_flush`, `flush_phase`, `wall` to 8.11, and test repeated navigation, charging, wake/sleep, BLE connection/messaging and LoRa reception. Partial fallback retains scratch transfers. No exact speed-up is guaranteed.

### B — optional direct DMA experiment

After A is confirmed, set `enable_direct_psram_dma = true`, build/flash again. Expected full frame `direct_bytes=406720`, `bytes=411640`, `transfers=12`, `convert=0`; only 4,920 bytes need a scratch copy. Verify visual integrity and all A tests while BLE/LoRa are active. An ineligible full-frame source may instead log `direct_bytes=0` and 21 transfers.

ESP32-S3 direct PSRAM DMA shares the MSPI memory bus. Espressif documents possible data loss/underflow if bandwidth is inadequate; there is a reported QSPI LCD underflow under concurrent Wi-Fi activity (esp-idf issue #18764). This watch uses BLE/LoRa rather than Wi-Fi in the current baseline, but actual bus contention is unknown. This is why B is disabled by default. If corruption, `DMA TX underflow`, display fault, hang or reset occurs, disable B, rebuild/flash. The existing display fault handling drains where possible and fails closed; no live retry is attempted on a potentially incomplete transfer. An SDK-level drain hang cannot be corrected by this wrapper. The borrowed framebuffer is persistent and must remain unchanged after an undrained fault.

### C — rollback / native baseline

Set both switches false to restore native RGB565 and the Stage 8.11 scratch transport; 64-byte alignment and split diagnostics remain. This is a source-level A/B rollback; no repository operation is required.

## Verification

93 host mock scenario executions passed (17 driver + 14 LVGL scenarios in each of default, direct-enabled and native/legacy configurations) using g++ with `-O2 -Wall -Wextra -Werror -fsanitize=undefined`. Tests cover complete frame bytes/order, direct source alignment and tail, 41 KB fallback and scratch growth, allocation/submit/drain failures including persistent drain failure, partial asynchronous draws, buffer fallback, wake-frame reuse, CPU lock and error paths. Mock tests do not exercise actual LVGL software blending, ESP-IDF SPI DMA/cache behavior, target compilation or battery life. No ESP-IDF toolchain was available. Native build, colors, timing and power verification remain pending. Tests are intentionally excluded from the delivered overlay.

Relevant upstream docs:
- https://lvgl.io/docs/open/9.5/main-modules/display/color_format.html
- https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/api-reference/peripherals/lcd/spi_lcd.html
- https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/api-reference/peripherals/spi_master.html
- https://github.com/espressif/esp-idf/issues/18764

The user compiles, flashes and uploads verified source to GitHub. Next development stage must use that published revision. Stage 8.13 logo and compiler work are not included.
