# Stage 8.9 — Display performance optimization

Baseline: `zebbel/meshcoreWatchUltraV2`, `main`, `5299a485e18b6f004d6340e7704d2250a43fa4c3`.

## Install

Extract this overlay at the repository root, replacing the included files only. Preserve local changes (especially your EEZ no-fade export). The CO5300 driver incorporates your 50-row scratch setting. No deletion, NVS erase, SD format or version change is required.

```sh
idf.py reconfigure
idf.py build
idf.py flash monitor
```

## What changed

- Two 41,000-byte LVGL draw buffers in PSRAM, one 41,000-byte internal DMA scratch. One-buffer fallback if second draw allocation fails.
- Asynchronous submission and owner-context completion: next strip renders during preceding transfer; final DMA drain before service returns, panel show/sleep or shutdown. Synchronous draw API retained.
- Refresh timing summaries on passes that submit pixels. No new task, polling, clock changes, changes to application policy or generated EEZ files.

## Test on the watch

Switch Info/Main/Charging repeatedly with fade disabled. Capture `LvglPort` `service:` log lines for complete redraws (`transfers=11`, `bytes=411640` normally). Compare elapsed `wall`, `lvgl_other`, `convert`, `submit`, and `wait` microseconds. `inflight<=` includes overlap and is an upper bound, not an actual SPI wire duration. For an A/B comparison set `use_double_buffer=false` in `watch_ui/LvglPort/LvglPort.cpp`, build and repeat with identical screens/settings. Set it back to true and turn `log_refresh_timings=false` when finished. Rendering may still be visible because the panel is updated progressively.

Check wake from touch/wrist/BOOT, sleep and wake cycles, charging brightness and pairing, normal MeshCore operations, shutdown/recovery. Inspect internal RAM and PSRAM during refresh, and compare power use before/after. Native build and physical behavior not yet verified by assistant.

Host tests: real edited translation units compiled with strict C++17 warnings and UBSan against SDK/LVGL mocks; eight scenarios passed (normal, single buffer fallback, display init failure, invalid flush area, short full refresh, scratch allocation failure, submit failure, drain failure/recovery). These are not hardware tests. No test harness in the production overlay.

See `docs/WATCH_UI_STAGE8.md`, `docs/watch_ui/LvglPort.md` and `docs/hardware/CO5300.md` for details. No publication authorized or performed.
