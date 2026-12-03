# LVGL port — Stage 6.5

Baseline: user-published `9998bbf605427a352f0e01176fcf436347065d4c`. User decisions 1A, 2A, 3A: official ESP-IDF managed LVGL 9.5.0, single 50-row PSRAM partial RGB565 buffer, dynamic PSRAM allocator hooks. Native ESP-IDF 6.1.1, no Arduino, no `esp_lvgl_port` or second GUI framework. No third-party edits or copies. Keep EEZ design, generated sources and application logic user-owned and untouched. No Flow runtime.

## Build

Extract the source overlay into the repository root. No files need deletion. Existing Git submodules are unchanged. Keep your existing `sdkconfig`, partition table, NVS and SD data. `watch_ui/LvglPort/idf_component.yml` pins `lvgl/lvgl` exactly `==9.5.0`; Component Manager must be enabled and able to obtain the package. `sdkconfig.defaults` retains all prior settings and adds the LVGL settings. The published baseline `sdkconfig` had no LVGL entries. Use:

```powershell
idf.py reconfigure
idf.py build
idf.py flash monitor
```

Keep the actual regenerated `dependencies.lock` and `sdkconfig` after verifying them on target; do not copy a synthetic lockfile or overwrite managed sources. Check `Select-String -Path sdkconfig -Pattern 'CONFIG_LV_USE_CUSTOM_MALLOC|CONFIG_LV_COLOR_DEPTH_16|CONFIG_LV_OS_NONE|CONFIG_LV_DRAW_BUF_STRIDE_ALIGN|CONFIG_LV_DRAW_SW_DRAW_UNIT_CNT'`. If defaults are not applied (e.g. preexisting LVGL choices in your local config), run `idf.py menuconfig`, set LVGL configuration to RGB565, external/custom malloc, OS NONE, stride alignment 1, buffer alignment 4, software drawing enabled and draw unit count 1. Enable Kconfig (`LV_CONF_SKIP`) and disable examples/demos and system monitor. Reconfigure/build. The port has compile-time version and configuration guards; do not bypass them. No need to erase flash or regenerate the entire SDK configuration.

## Memory and transport

- 410 × 502, native RGB565. One 410 × 50 × 2 = 41,000-byte partial buffer (aligned, boot-lifetime PSRAM). Full frame would be 411,640 bytes. There is no full framebuffer or second buffer.
- Custom LVGL allocator functions in `LvglMemory.c` use `heap_caps_malloc`, `heap_caps_realloc` and `heap_caps_free` with `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`. No silent internal fallback: protect internal BLE, ISR and DMA resources. Independent LVGL memory pools are unsupported; heap monitor reports the **shared** PSRAM heap (including MeshCore etc.), not LVGL-only metrics. Allocation failure returns NULL; upstream assertions and upstream out-of-memory behavior remain unchanged. No promise of recovery from every upstream allocation failure.
- CO5300 retains its 6,560-byte private internal DMA scratch, allocated only when drawing, freed on successful sleep. Port never gives PSRAM directly to SPI DMA. Native RGB565 words are passed unchanged; CO5300 handles wire byte order. No panel driver speed/power or reset change.
- LVGL invalidation coordinates are inclusive. Round to full width and even half-open Y bounds; clamp to physical height, including the final two rows. Kconfig stride alignment 1 gives packed 820-byte rows. LVGL uses the same rounder to determine a chunk height, so 50 rows fit. Reject incorrect geometry, color format, active stride and buffer pointer/length before invoking the driver. Flush is synchronous; always call `lv_display_flush_ready`, even on failure. Stop further writes in that refresh after the first error; suspend after the refresh/handler returns. No automatic wake/retry. Status counts attempted failing and successful driver-level flushes; suppressed callbacks after the first error are only released, not counted as failed I/O.

## Ownership and lifecycle

`watch_ui/LvglPort/include/LvglPort.h` is owner-only. The port itself creates no mutex, ISR call, thread, background timer handler, or periodic polling. The combined-stage WatchUI task is the caller. In 6.5 the Main-owned coordinator called `init()` once; in combined 6.6/6.7 the dedicated WatchUI task calls it after Startup. It allocates the buffer, initializes LVGL, registers the default display and sets `esp_timer_get_time()/1000` as the monotonic tick callback. No periodic `lv_tick_inc` timer. At port initialization LVGL timer processing is disabled; the panel remains sleeping until the owner wakes it. The buffer and LVGL objects remain allocated while rendering is suspended. The combined-stage owner compiles and invokes EEZ and adds touch input; see WatchUI.md.

Combined 6.6/6.7 owner sequence (see [WatchUI](WatchUI.md)): wake CO5300 blank, select current UI screen, `resume()`, `refresh_full()` and only on success call CO5300 `show()`. `refresh_full()` invalidates the active screen, calls `lv_refr_now` and verifies contiguous full-height successful flush coverage; no automatic show. `service(next_ms)` calls LVGL's timer handler only while rendering is enabled and hardware is awake, returning the next deadline or `LV_NO_TIMER_READY`. `suspend()` disables LVGL timers before the owner sleeps the panel. The elapsed monotonic time continues across suspend; animation/timer resume semantics and task scheduling policies belong to 6.6. Handle the first wake contact and all input/power/VBUS/inactivity policy in 6.6. Do not invoke the owner APIs from callbacks reentrantly or from another task.

Historical 6.5 startup log (confirmed on target):

```text
I (...) LvglPort: Ready: LVGL 9.5.0, 410x502 RGB565, PSRAM buffer=41000 bytes (50 rows), rendering suspended
I (...) watch_ui: Foundation initialized
```

This historical 6.5 startup intentionally did not show graphics. The combined 6.6/6.7 startup should now show the existing EEZ interface. The port logs explicit buffer/creation errors and coordinator continues headless when they are returned. Native initialization was subsequently confirmed by the user; rendering remains to be verified in combined 6.6/6.7.

## Verification

External host harness (not in production ZIP) compiled the actual first-party C allocator and C++ port with GCC/G++ C17/C++17, `-Wall -Wextra -Werror`, ASan and UBSan. Mocked LVGL, ESP-IDF heap, clock and CO5300. 782 assertions passed: init allocation/creation/stride failures and cleanup; one PSRAM buffer, idle/no rendering and idempotence; millisecond conversion/wrap; all 502 individual row invalidations and clipping; full-frame 11-strip coverage; timer handler and suspend; incomplete redraw, bad area/stride/pointer, driver failure, flush release and explicit retry; PSRAM capability flags, realloc preservation, zero size, monitoring and integrity result. This checks our boundary logic only, not the real LVGL renderer or ESP-IDF linker/Kconfig. No native build, optical, touch, sleep/current or RF regression measured here. No claim that physical motion testing was completed. User performs normal target build and startup, then publishes. See [roadmap](ROADMAP.md).

Upstream references: [Registry 9.5.0](https://components.espressif.com/components/lvgl/lvgl/versions/9.5.0), [tag v9.5.0](https://github.com/lvgl/lvgl/tree/v9.5.0), [display setup](https://lvgl.io/docs/open/9.5/main-modules/display/setup), [invalidation constraints](https://lvgl.io/docs/open/9.5/main-modules/display/redraw_area).

### Target acceptance

3 December 2026: native ESP-IDF 6.1.1 startup, ELF `c07699ff9`, expected LvglPort initialization at 2.087 s, MeshCore ready at 3.137 s, BHI ready at 7.487 s. After BLE internal free 223415 B (largest 147456), PSRAM free 7679536 B; compared with 6.4, internal free -620 B and PSRAM free -47460 B. User published `208ec611`. Actual panel output not established by this suspended startup.
