# Stage 8.14 — Dirty-region rendering and optional TE synchronization

Baseline: GitHub `main` at `3fb8f625f31e27523639e2d65128363c85ada510` (user-published Stage 8.13). Production overlay only. No test files, scripts, generated EEZ files, logo changes, machine-local options or GitHub mutations.

## Installation

Extract at the existing repository root, replacing the included files. Use the normal ESP-IDF environment on any development machine:

```sh
idf.py build
idf.py flash monitor
```

The source contains all optimization settings. Existing LVGL `-O2`, 80–240 MHz power management, RGB565_SWAPPED, internal scratch, 40 MHz QSPI and disabled direct PSRAM DMA are preserved.

## Test A — default dirty-region mode

`watch_ui/LvglPort/LvglPort.cpp`:

```cpp
constexpr bool prefer_full_frame = true;
constexpr bool dirty_regions = true;
```

The 411,640-byte PSRAM allocation stays screen-sized, but LVGL PARTIAL mode renders only invalidated full-width even-row bands. LVGL 9.5.0 screen load invalidates its root; the complete area fits into the single buffer, so page changes still render before transfer. Smaller bands are packed at the buffer base, not offset in Y. CO5300 sends the completed bands via its existing scratch pipeline. The actual dirty area depends on widget invalidation, layout and LVGL merging; do not assume a particular label size.

Expected startup: `mode=dirty` and `TE synchronization: off`. Normal full redraw: `bytes=411640`, normally `transfers=21`, `convert=0`, `direct_bytes=0`. Example 40-row band: `bytes=32800`, `transfers=1` (92% less payload than a full frame). Several bands in one service may increase the totals. A clock, battery or icon change on the same screen should not necessarily redraw the whole display. Confirm correct pixels above and below each band, no stale/shifted rows and correct colors. Switch screens repeatedly; check charging transitions, sleep/wake, touch/wrist wake, blank-frame reuse, BLE/LoRa and shutdown. Forced redraw and initial wake still require complete coverage unless a matching completed blank frame has already been updated by all pending dirty bands. Existing 50-row async fallback remains when the screen-sized allocation fails.

## Test B — optional TE synchronization

After Test A passes, optionally edit `hardware/CO5300/include/CO5300.h`:

```cpp
constexpr bool enable_te_sync = true;
```

Build/flash normally, no flags. Keep `enable_direct_psram_dma=false`. The board already defines GPIO6 and the panel init already issues DCS 0x35, parameter 0. No new panel commands. The experimental rising-edge interrupt is active only during a complete visible frame's bounded pre-submission wait. Its own semaphore is independent of WatchUI notifications. It is not enabled for blank redraw, widget bands, sleep or small-buffer fallback. If no edge arrives in nominal 25 ms (tick rounding and scheduling apply), proceed unsynchronized and suppress further waits until next wake. GPIO setup/control errors also fall back. The default off isolates the dirty-rendering change and avoids possible latency. Real TE pulse routing/polarity/phase remains unverified. A ~27 ms full transfer may span more than one scan cycle, so no guarantee of tear-free or instant change. Compare visual behavior with TE off/on; keep it off if no improvement or if timeouts occur.

## Logs

- `mode=dirty`: screen-sized partial-rendering buffer; `full`: Stage 8.13 legacy FULL; `partial`: small-buffer fallback.
- `bytes`, `transfers`: total payload and physical color submissions per service or explicit refresh.
- `te_wait`: elapsed bounded wait (microseconds); `te_edges`, `te_timeouts`: event deltas. All zero with default TE off.
- `before_flush`: time to first validated flush callback; `flush_phase`: rest of elapsed pass, including TE wait and possibly later band rendering. For multi-band updates this is not isolated visible drawing time.
- `lvgl_other`: wall time minus copy, conversion, submission, drain and TE waiting; includes scheduler and other LVGL work.

## Rollback

Set `dirty_regions=false` in `LvglPort.cpp` to restore Stage 8.13 FULL rendering. Set `enable_te_sync=false` in the CO5300 header to disable the experiment. Keep these settings in the repository so the build is machine-independent. No command-line switches.

## Host verification / limits

Verified all changed baseline files against GitHub blob hashes (including unchanged public LvglPort header before editing). Inspected pinned upstream LVGL v9.5.0 partial buffer and screen-invalidation implementation. Compiled actual modified C++ driver and port against host SDK/LVGL mocks with GCC C++17 `-O2 -Wall -Wextra -Werror -fsanitize=undefined`. 59 scenario executions passed: 13 default driver, 13 TE-enabled driver, 19 dirty-port, 14 legacy-port. Covered existing RGB565 byte order, scratch DMA ownership, complete frame ordering, allocation/failure paths, nonzero-Y dirty bands, exact payload, screen changes, blank-frame reuse with newer bands, coverage failure, suspend/resume and CPU lock release. TE mock covers edge, timeout, suppression until wake, setup/control failure and no waiting while blank or on small bands. These are mocked scenarios, not real LVGL rendering or actual electrical signal tests. No native ESP-IDF toolchain or physical watch available here. Native compile, colors, optical TE effect, power use and complete hardware regression remain pending.

Suggested commit after hardware acceptance: `Stage 8.14 - Dirty Region Rendering and TE Synchronization`.
