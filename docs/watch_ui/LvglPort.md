# LvglPort — single-owner LVGL bridge

[WatchUI](WatchUI.md) · [Header](../../watch_ui/LvglPort/include/LvglPort.h) · [Component](../../watch_ui/LvglPort/) · [CO5300](../hardware/CO5300.md)

Namespace `watch_ui::lvgl_port`. Exact official managed LVGL 9.5.0. Owner task only after Startup, including status and all LVGL access. The production configuration uses one aligned 410 × 502 RGB565_SWAPPED PSRAM buffer (411,640 bytes) in LVGL PARTIAL mode, large enough to hold a full invalidation without rendering in strips. If that allocation fails, use two aligned 410 × 50 PSRAM partial buffers (41,000 bytes each; 82,000 bytes total), `buffer_rows=50`, with single-buffer fallback. Project-owned PSRAM dynamic allocator without internal fallback; immutable font/image assets in flash. CO5300 separately allocates 41,000-byte internal DMA scratch as needed. No independent task or implicit wake.

The following diagram describes the automatic small-buffer fallback.

```mermaid
flowchart TD
U["WatchUI"] --> L["LVGL timer handler / invalidation"]
L --> A["Render into PSRAM buffer A or B"]
A --> F["Wait for preceding DMA before next submission"]
F --> C["CO5300 async copy / submit"]
C --> D["Private internal DMA scratch / SPI3"]
C --> A
D --> R["Owner drains final transfer before return"]
```

## API

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t init()` | Owner creates LVGL/display/tick source, rendering suspended; no timer handler or panel wake. |
| `Status get_status()` | Owner-only copy. |
| `lv_display_t *get_display()` | Borrowed owner-only LVGL display pointer; never share with Main. |
| `esp_err_t resume()` | Panel must already be awake blank; resume timers/invalidate. |
| `void suspend()` | Drain any outstanding flush and stop LVGL timer processing before panel sleep. |
| `esp_err_t refresh_full()` | Ensure full successful frame with coverage validation after final DMA drain, before show. Force redraw unless eligible for blank-frame reuse. |
| `esp_err_t service(uint32_t &next_ms)` | Run handler, drain final DMA, report next deadline (LV_NO_TIMER_READY allowed); owner schedules wait. |

`Status`: initialized/rendering booleans, buffer_bytes (total allocated draw storage)/successful_flushes/failed_flushes uint32_t, last_error esp_err_t. Invalidation expands to full-width even Y strips. Flush verifies selected RGB565 color format and packed stride (820 B), active buffer identity and count; completion is recorded only after the SDK queue drains. Latches errors, releases LVGL flush state, and suspends after failed service. LVGL monotonic tick continues during suspend, so animations may finish on resume. No panel show after failed refresh. No separate rendering thread. Screen-sized storage has a low-memory fallback; all transfers copy into driver-owned internal DMA scratch. For build fonts and LVGL/EEZ version see [EEZ](EEZ.md). Earlier design context is in [the Stage 7 architecture record](../history/Architecture-stage7.md).

## Rendering and buffer ownership

LVGL 9.5 PARTIAL mode is used even with a screen-sized buffer. A full invalidation fits in 411,640 bytes, so an ordinary page change renders before transmission. Dirty updates are packed full-width bands at the **base** of the active buffer, not offset by screen Y. The panel requires X=0 and even half-open Y bounds; the invalidation callback expands/clamps accordingly. After a dirty update the buffer is not a persistent complete framebuffer. RGB565_SWAPPED is mandatory for LVGL; the color format, active buffer identity, packed stride, alignment, byte count and geometry are checked before submission. No byte conversion is needed in the LVGL path. Allocations retain at least 64-byte alignment and PSRAM ownership.

With full-capacity storage, each completed band is sent synchronously. Large bands use the driver's internal dual-slot pipeline; small bands use one transfer when they fit in 41,000 bytes. If the screen-sized allocation fails, two 50-row PSRAM buffers are attempted, or one if the second allocation fails. In this fallback the owner waits for the previous flush after LVGL has rendered the other buffer. The final pending DMA is explicitly drained before returning from service or refresh, sleep, brightness changes or show. Completion counters and full-refresh coverage count only drained transfers. No ISR calls LVGL.

Resume invalidates the root and clears the previous full-screen identity. A prior full frame may be reused only while the panel is still blank, for the same screen in the same wake cycle, with any newer dirty bands processed and all transfers drained. Otherwise a full redraw is required; incomplete coverage or a transfer error prevents show. A dirty callback for another screen invalidates reuse. Display faults suspend rendering without introducing automatic retries.

## CPU and build policy

The owner acquires `ESP_PM_CPU_FREQ_MAX` during service/full refresh, through final drain, then releases it. The system ceiling is 240 MHz, minimum 80 MHz. Lock create/acquire failure falls back with a warning; release failure is fatal to avoid leaking a PM lock. The root CMakeLists applies private `-O2` to the pinned LVGL component after project configuration; other components, SDK configuration and assertions are unchanged. No custom build arguments or cache options. Neither rendering mode nor CPU boost has a legacy A/B switch. No new task, periodic tick or independent wake mechanism.

## Operational logging

The standard build logs initialization, mode (`dirty` for screen-sized PARTIAL, `partial` for small-buffer fallback), allocation warnings and faults. Stage 11 removes retired refresh profiling and driver timing counters. Rendering, TE synchronization, DMA completion, fallback and CPU boost locks remain unchanged. See [CO5300](../hardware/CO5300.md) and [display performance history](../history/DisplayPerformance.md) for historical measurements. No SD image loader is planned until a real application requirement arises.
