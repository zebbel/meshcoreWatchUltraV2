# Stage 8.10 — Render-first display optimization

Baseline: user-provided Stage 8.9 overlay, itself based on `zebbel/meshcoreWatchUltraV2`, `main`, `5299a485e18b6f004d6340e7704d2250a43fa4c3`. The Stage 8.9 native boot on 5 December 2026 is confirmed by the user log. The two newly included build/system files were read from that pinned GitHub baseline; no repository write was made.

## Install

Extract this ZIP at the repository root, replacing only included files. Preserve your generated EEZ export (including zero fade), local UI edits, and existing `sdkconfig`. The ZIP includes the Stage 8.9 display changes as well as Stage 8.10. No erase, SD formatting or version bump required. Back up or compare your local `hardware/System/System.cpp` and `watch_ui/LvglPort/CMakeLists.txt` if you have edited them independently.

```sh
idf.py reconfigure
idf.py build
idf.py flash monitor
```

## Implementation

- Default: one 411,640-byte full-frame RGB565 PSRAM buffer. LVGL renders before the first display transfer. The CO5300 sends eleven 50-row-or-smaller strips (last 2 rows). No extra internal DMA buffer or changed QSPI frequency. A failed full allocation falls back to two 41,000-byte partial buffers, then one if the second cannot be allocated. Full mode is experimental: small invalidations redraw the whole frame; the panel still updates sequentially, not atomically.
- Paired 32-bit RGB565 conversion with aligned fast path and scalar fallback; preserve native source pixels and private DMA ownership.
- Scoped `ESP_PM_CPU_FREQ_MAX` lock for awake render service/full refresh, through final DMA completion. The global DFS maximum is 240 MHz, minimum 80 MHz; automatic light sleep and the USB VBUS guard are unchanged. **240 MHz is a system-wide ceiling**, so other active tasks may use it, and the impact on battery life is unknown. A failed lock create/acquire falls back to normal rendering. A failed release is fatal rather than silently leaking a lock.
- A completed full-mode frame may be reused at the final blank-panel wake refresh only within the same resume cycle and on the same active screen. Pending invalidations are still rendered and failures prevent show. If the screen changes without a new flush, force a redraw. Partial-mode fallback, visible explicit redraws and resume after sleep still force full coverage. Set `reuse_blank_frame=false` to restore the prior always-force behavior.
- Expanded timing logs. No new task, timer, polling, screen policy, BLE/LoRa/GPS, touch, generated EEZ, or shutdown code changes.

## On-target A/B test

In `watch_ui/LvglPort/LvglPort.cpp`:

| Setting | Default | Alternative |
| --- | --- | --- |
| `prefer_full_frame` | `true` | `false` restores the 50-row partial pipeline |
| `use_double_buffer` | `true` | `false` selects one partial buffer (only in partial mode) |
| `boost_render_cpu` | `true` | `false` removes the explicit render lock |
| `reuse_blank_frame` | `true` | `false` always forces final full wake redraw |
| `log_refresh_timings` | `true` | `false` disables diagnostic summaries |

In `hardware/System/System.cpp`, `max_cpu_mhz=240` by default; change to `160` for the previous system DFS ceiling. Disabling the render lock alone does not restore 160 MHz operation. The existing PowerService startup message may still say `80-160 MHz unchanged`; that old informational string is not authoritative. Check `pm: Frequency switching config: CPU_MAX: 240` and `System: Power management configured: 80-240 MHz` instead.

1. Flash the default settings; expect `LvglPort: Ready` with `411640 bytes`, `mode=full`, and `CPU lock=enabled` (unless allocation/lock fallback occurs). Switch Info/Main/Charging repeatedly while awake and compare with the zero-fade Stage 8.9 test. Capture `service:` log lines, especially page switches. Complete frames have `transfers=11, bytes=411640`. A clean already-completed blank frame may log `full: reused completed blank frame` instead of a second transfer.
2. Compare `wall`, `lvgl_other`, `convert`, `submit`, `wait`, `before_flush`, `flush_phase` and `cpu=240/240 MHz, boost=1` when the lock succeeds. `before_flush` includes scheduling and LVGL work before the first callback; `flush_phase` includes conversion and DMA plus any remaining work. `inflight<=` is an upper bound, not SPI wire time. Full mode should move rendering time before visible writes, but total latency and small-update workload may increase. Screen pointer values identify screens within one boot only.
3. Set `prefer_full_frame=false`, keeping the clock and conversion changes, and repeat the same switches. Then optionally restore `max_cpu_mhz=160` to isolate the clock effect. Compare appearance as well as latency. Disable logs when done.
4. Check colors, touch/BOOT/wrist wake, repeated sleep/wake, charging brightness, USB reconnect, battery-only operation, BLE pairing and companion communication, LoRa reception/transmission and safe shutdown/recovery. Compare internal RAM, PSRAM, idle/awake current and thermal behavior. No power or visual acceptance claim yet.

## Host verification

C++17 with `-O2 -Wall -Wextra -Werror -fsanitize=undefined` against local SDK, LVGL and panel mocks: 14 port/conversion scenarios passed (all RGB565 values with alignment/length/guard checks; normal full-frame and blank reuse including dirty/new screen and visible redraw; partial double fallback; partial single fallback; display creation failure; PM lock create failure; PM lock acquire failure; full transfer submit failure; partial drain failure; invalid area; short full frame; allocation failure; incomplete partial full-refresh coverage; service transfer error). A separate System mock scenario verified the 240/80 MHz configuration, automatic light-sleep flag and USB guard acquire/release/idempotency. Actual edited `LvglPort.cpp`, `Rgb565Wire.h`, and `System.cpp` were compiled, with mock transport, LVGL and SDK APIs; the complete driver/firmware and actual target SDK were not compiled here. Mock results do not prove real LVGL behavior, SPI timing, lock implementation, or physical behavior. Native ESP-IDF and watch acceptance pending.

No release, version increment, commit, push or publication performed.
