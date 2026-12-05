# LvglPort — single-owner LVGL bridge

[WatchUI](WatchUI.md) · [Header](../../watch_ui/LvglPort/include/LvglPort.h) · [Component](../../watch_ui/LvglPort/) · [CO5300](../hardware/CO5300.md)

Namespace `watch_ui::lvgl_port`. Exact official managed LVGL 9.5.0. Owner task only after Startup, including status and all LVGL access. Stage 8.14 defaults to one aligned 410 × 502 RGB565_SWAPPED PSRAM buffer (411,640 bytes) in LVGL PARTIAL mode, large enough to hold a full invalidation without rendering in strips. If unavailable or disabled, use two aligned 410 × 50 PSRAM partial buffers (41,000 bytes each; 82,000 bytes total), `buffer_rows=50`, with single-buffer fallback. Project-owned PSRAM dynamic allocator without internal fallback; immutable font/image assets in flash. CO5300 separately allocates 41,000-byte internal DMA scratch as needed. No independent task or implicit wake.

The following diagram describes the partial-buffer fallback (Stage 8.9 pipeline).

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
| `esp_err_t refresh_full()` | Ensure full successful frame with coverage validation after final DMA drain, before show. Force redraw unless eligible for blank-frame reuse in Stage 8.10. |
| `esp_err_t service(uint32_t &next_ms)` | Run handler, drain final DMA, report next deadline (LV_NO_TIMER_READY allowed); owner schedules wait. |

`Status`: initialized/rendering booleans, buffer_bytes (total allocated draw storage)/successful_flushes/failed_flushes uint32_t, last_error esp_err_t. Invalidation expands to full-width even Y strips. Flush verifies selected RGB565 color format and packed stride (820 B), active buffer identity and count; completion is recorded only after the SDK queue drains. Latches errors, releases LVGL flush state, and suspends after failed service. LVGL monotonic tick continues during suspend, so animations may finish on resume. No panel show after failed refresh. No separate rendering thread. Screen-sized storage is optional; the production configuration copies into internal DMA scratch rather than borrowing PSRAM. For build fonts and LVGL/EEZ version see [EEZ](EEZ.md). Earlier design context is in [the Stage 7 architecture record](../history/Architecture-stage7.md).

## Stage 8.9 — pipelined transfers and timing

LVGL 9.5.0 partial double buffering renders the next strip before calling `lv_display_set_flush_wait_cb`'s callback for the previous strip. The callback drains the CO5300 queue in the existing UI owner context and calls `lv_display_flush_ready`. The next flush copies native RGB565 to the driver's private scratch and submits asynchronously. The final pending strip is explicitly drained before `service()` or `refresh_full()` returns. Thus neither display sleep, shutdown, brightness changes nor panel show can reuse or free in-flight DMA storage. Full-refresh coverage counts completed strips, including the last strip. Single-buffer fallback uses the same callback but waits before rendering the next strip. No extra task, ISR callback, polling timer, CPU clock change, or generated EEZ change.

`use_double_buffer` in `LvglPort.cpp` defaults to true; set false to compare the equivalent serial pipeline with the same 50-row DMA buffer. `log_refresh_timings` defaults to true for this diagnostic delivery; set false to suppress timing reports after measuring. Logs occur only after a pass submits pixels, never on idle/asleep passes. Counter accumulation remains active. All times are microseconds:

| Field | Meaning |
| --- | --- |
| `wall` | Elapsed handler or full-refresh time through final DMA completion, before logging. |
| `lvgl_other` | Wall time minus conversion, submission and blocking drain; includes rendering, other LVGL work, scheduler/preemption and bookkeeping. Not isolated CPU rendering time. |
| `convert` | RGB565 byte conversion/copy time. |
| `submit` | SDK draw submission time (including commands and any SDK blocking). |
| `wait` | Time blocked draining queued DMA after submission. |
| `inflight<=` | Sum of submission-to-drain durations; upper bound on transfer completion latency, including overlap with rendering. Not measured wire time; do not add to wall or wait. |
| `transfers`, `bytes` | Successful color submissions and payload bytes in that pass. A full-screen redraw normally submits 11 strips and 411,640 bytes. |

Retain the user's zero-fade export and 50-row scratch. The panel still displays progressive writes; double buffering reduces elapsed drawing time but does not guarantee atomic page changes. Native timing, visual acceptance and battery impact pending. See [Stage 8.9 handover](../WATCH_UI_STAGE8.md#stage-89--display-performance-optimization).


## Stage 8.10 — render first, then transfer

The user's Stage 8.9 target boot confirmed 11 transfers and 411,640 bytes per full refresh. Six passes took 153–409 ms; blocking DMA wait was about 1–2 ms, conversion 29–59 ms and `lvgl_other` 100–354 ms. These are elapsed measurements, not isolated CPU timing.

- Default `prefer_full_frame=true`: LVGL FULL mode renders the complete frame before calling the flush callback. CO5300 sends the completed image in the existing 50-row strips, draining each before reusing scratch. Panel updates remain sequential; no TE sync or atomic display swap is claimed. Small invalidations also redraw the entire screen in this experimental mode. Disable it for efficient dirty-region updates and the Stage 8.9 pipeline.
- Default `boost_render_cpu=true`: owner-scoped `ESP_PM_CPU_FREQ_MAX` lock during `service()` / `refresh_full()` through final drain; released on all normal and display-error returns. A lock create/acquire failure logs a warning and renders without the boost; release failure is fatal, consistent with System PM lock handling. `hardware/System/System.cpp` sets the global DFS ceiling to 240 MHz (minimum remains 80 MHz). Other active tasks can also use 240 MHz. USB guard and automatic light sleep remain configured as before. No per-render global PM reconfiguration.
- Default `reuse_blank_frame=true`: after an already-completed full-mode frame in the same resume cycle, `refresh_full()` can avoid a forced second invalidation while the panel is blank and the active screen matches. It still calls `lv_refr_now()` to process pending invalidations, forces a complete redraw when the active screen changes without a new full flush, and never accepts a failed transfer. Resume/suspend discard the cached screen identity. Partial-mode fallback and visible explicit refresh still force full coverage. Disable reuse to reproduce the original wake path.
- The CO5300 copy uses aligned 32-bit paired byte swaps with a native-word fallback. Caller pixels and internal DMA scratch remain separate.

New diagnostics: `mode`, `cpu` (start/end MHz snapshots while the render lock is held, using the IDF private clock query), `boost` (lock acquisition success), `before_flush` (elapsed from start until first validated flush callback; includes LVGL and scheduling), `flush_phase` (remaining wall time through final DMA completion, including conversion, scheduling and any partial-mode interleaved rendering), and `screen` (active LVGL screen pointer, a per-boot correlation token, not a screen name). A reused blank frame logs a separate message without transfer timings. Set `log_refresh_timings=false` after measuring. `inflight<=` and `lvgl_other` retain their previous definitions. Full-mode `successful_flushes` counts LVGL frame callbacks, while transport counters count physical strips.

Host tests against SDK/LVGL/panel mocks passed; native ESP-IDF 6.1.1 build and watch visual/power regression are pending. See `README_STAGE8_10.md` for A/B settings and test procedure.

## Stage 8.11 — flush-phase optimization

Target Stage 8.10 logs show CPU boost at 240/240 MHz, nine full refreshes of 115–320 ms (mean 149.65 ms); eight ordinary samples are 115–136 ms. Conversion is ~49–51 ms and flush phase ~73–75 ms despite render-first mode. Stage 8.11 preserves FULL rendering, partial fallback, 240 MHz boost, wake reuse, and final drain. The CO5300 transport now overlaps conversion and DMA within its original scratch allocation, and bulk-copies from PSRAM before swapping in internal RAM. A complete default full frame now uses 21 transfers of 24 rows or less and 411,640 bytes. `inflight<=` includes conversion overlap and is not wire time; compare `flush_phase`, `convert`, `wall` and visible screen behavior with the prior build. An occasional slow `before_flush` remains a separate LVGL/scheduling issue. Target timing, power, and visual acceptance pending.

## Stage 8.12 — native swapped RGB565

Select `LV_COLOR_FORMAT_RGB565_SWAPPED` (already supported in the committed sdkconfig) before setting buffers. The same packed 820-byte stride, full frame size 411,640 bytes, and partial fallback are preserved. Allocations are aligned to at least 64 bytes for optional direct DMA. The flush validates the selected color format, active LVGL buffer and bounds; only full-frame wire-order flushes use `draw_wire_frame()`. Partial flushes use the existing async scratch API with explicit pixel order. The CPU boost, blank-frame reuse, final drain, and suspend policy are unchanged. `copy` and `convert` are now separate timings; compare their sum to Stage 8.11 `convert`. `direct_bytes` distinguishes optional borrowed PSRAM DMA from scratch transfers. `lvgl_other` subtracts both copy and swap; it is not pure renderer time. Check `before_flush` as well as `flush_phase`, since swapped rendering may move work into LVGL. Real LVGL rendering and exact colors must be validated on the watch; host mocks exercise buffer contracts but do not render pixels. Set `render_swapped_rgb565=false` and `enable_direct_psram_dma=false` to restore native/scratch mode. See `README_STAGE8_12.md`.


## Stage 8.13 — LVGL-only compiler optimization

The repository root CMakeLists unconditionally appends private `-O2` to the managed LVGL component target after `project()`. SDK debug settings and assertions remain unchanged. No additional build arguments or machine-local cache options are required; any previous cached setting is ignored. Inspect `build/compile_commands.json` to verify the effective last optimization flag for LVGL source files and unchanged flags for other components. Stage 8.12 A remains the target baseline (swapped RGB565, internal scratch, direct PSRAM DMA disabled). No rendering-mode or transport changes. The Main screen logo and EEZ source are intentionally untouched. The SD-backed asset idea is separate work; do not hold SD sessions across LVGL rendering or other SPI operations. See `README_STAGE8_13.md` for test protocol.

## Stage 8.14 — full-capacity dirty-band rendering

The default `prefer_full_frame=true`, `dirty_regions=true` selects LVGL 9.5 PARTIAL mode with the existing 411,640-byte allocation. This is intentionally not DIRECT mode: each rendered region is packed at the start of the active buffer, with stride 820 B. The pinned LVGL implementation derives partial chunk capacity from `data_size / stride`; screen load invalidates the new root and the complete 502-row area fits in one buffer. Thus full-screen navigation and wake retain render-first behavior without making every ordinary invalidation a full-screen redraw. The rounding callback still expands X to the whole 410-pixel width and Y to even half-open bounds because of the panel contract. Multiple disjoint dirty bands may produce separate LVGL callbacks; the driver sends each completed band synchronously, with two-slot transport for large bands. Only a complete screen may call `draw_wire_frame()`. `enable_direct_psram_dma=false` remains the production setting after the underflow in 8.12 B.

The full-capacity buffer is not a persistent complete framebuffer after a dirty update. Do not offset the callback pointer by the band's Y position or use stale contents as a full screen. Explicit refresh and resume invalidate the root unless a complete screen was already sent in this blank wake cycle. Reuse requires matching active screen, all pending bands processed, no errors and final DMA drain; a partial flush for a different screen invalidates the cached full-screen identity. A failed or incomplete forced refresh must not permit show. If the screen-sized allocation fails, the established 50-row single/double-buffer async fallback and coverage checks remain active. `dirty_regions=false` in `LvglPort.cpp` restores the Stage 8.13 FULL renderer; no command-line option or cache switch.

`mode=dirty` identifies full-capacity PARTIAL operation; `mode=full` is legacy FULL, `mode=partial` is the small-buffer fallback. `bytes` and `transfers` are accumulated across the service pass. A full frame remains 411,640 B / normally 21 submissions; a single 40-row band is 32,800 B / 1 submission. `before_flush` includes time to the first callback; `flush_phase` includes any later band rendering and optional TE wait, not just optical drawing. New `te_wait`, `te_edges`, `te_timeouts` counters describe the optional CO5300 experiment. `lvgl_other` excludes TE waiting as well as copy, swap, submit and drain. No new UI task, GUI tick, image/EEZ or compiler changes. See `README_STAGE8_14.md` for target acceptance.


## Stage 8.15 — display clock experiment

No changes to LvglPort or LVGL configuration. Stage 8.14 dirty-band rendering, full-screen page rendering, CPU lock, RGB565_SWAPPED, blank-frame reuse and DMA ownership are retained. The CO5300 requests 80 MHz QSPI instead of 40 MHz. Compare `flush_phase - te_wait` for complete visible frames with the Stage 8.14 measured mean of 26.45 ms. Keep `before_flush`, `bytes`, `copy`, TE edge/timeout counts and visual correctness in the comparison. The 411,640-byte payload alone has an ideal 10.291 ms transmission time at 80 MHz on four lanes; actual time also includes driver commands, scratch copies and scheduling. Partial updates should remain smaller than full-screen changes. See `README_STAGE8_15.md`.
