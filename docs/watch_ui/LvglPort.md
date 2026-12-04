# LvglPort — single-owner LVGL bridge

[WatchUI](WatchUI.md) · [Header](../../watch_ui/LvglPort/include/LvglPort.h) · [Component](../../watch_ui/LvglPort/) · [CO5300](../hardware/CO5300.md)

Namespace `watch_ui::lvgl_port`. Exact official managed LVGL 9.5.0. Owner task only after Startup, including status and all LVGL access. One aligned 410 × 50 RGB565 PSRAM partial buffer (41,000 bytes), `buffer_rows=50`. Project-owned PSRAM dynamic allocator without internal fallback; immutable font/image assets in flash. CO5300 separately allocates 6,560-byte internal DMA scratch as needed. No independent task or implicit wake.

```mermaid
flowchart TD
U["WatchUI"] --> L["LVGL timer handler / invalidation"]
L --> B["PSRAM 50-row partial buffer"]
B --> F["Flush: full-width even rows / validate stride"]
F --> C["CO5300 synchronous draw"]
C --> D["Internal DMA scratch / SPI3"]
F --> R["Always signal flush ready"]
```

## API

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t init()` | Owner creates LVGL/display/tick source, rendering suspended; no timer handler or panel wake. |
| `Status get_status()` | Owner-only copy. |
| `lv_display_t *get_display()` | Borrowed owner-only LVGL display pointer; never share with Main. |
| `esp_err_t resume()` | Panel must already be awake blank; resume timers/invalidate. |
| `void suspend()` | Synchronously stop LVGL timer processing before panel sleep. |
| `esp_err_t refresh_full()` | Full successful redraw with coverage validation before show. |
| `esp_err_t service(uint32_t &next_ms)` | Run handler, report next deadline (LV_NO_TIMER_READY allowed); owner schedules wait. |

`Status`: initialized/rendering booleans, buffer_bytes/successful_flushes/failed_flushes uint32_t, last_error esp_err_t. Invalidation expands to full-width even Y strips. Flush verifies native packed stride (820 B), source and count; always calls flush_ready, latches errors, suspends after failed service. LVGL monotonic tick continues during suspend, so animations may finish on resume. No panel show after failed refresh. No separate rendering thread or framebuffer. For build fonts and LVGL/EEZ version see [EEZ](EEZ.md). Earlier design context is in [the Stage 7 architecture record](../history/Architecture-stage7.md).
