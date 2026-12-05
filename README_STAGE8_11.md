# Stage 8.11 — faster visible frame transfer and cleaner logs

Baseline: Stage 8.10 overlay, confirmed running by the user's ESP-IDF 6.1.1 monitor output. No change to generated EEZ files, fade settings, display brightness policy, sensor configuration, LoRa/BLE or sleep policy. No GitHub writes or release/version change.

## Install on your existing Stage 8.10 checkout

Extract the ZIP into the repository root, overwriting the included files. Then run:

```sh
python3 apply_stage8_11_sensor_names.py
idf.py build
idf.py flash monitor
```

On Windows use `python` instead of `python3` if needed. The BHI260AP file is not part of the uploaded Stage 8.10 overlay. The script applies a narrowly scoped, verified-source transformation to your local `hardware/BHI260AP/BHI260AP.cpp`; it checks all expected definitions and log statements before writing, preserves CRLF, and is idempotent. It stops without editing on mismatched source. If you have local BHI edits, compare first. The ZIP is incremental, not a complete firmware project.

## Display changes

Stage 8.10 monitor: 9 full-frame refreshes, mean 149.65 ms (115.10–319.81 ms), typical 115–136 ms, conversion 49–51 ms and flush phase 73–75 ms. One slow frame has ~245 ms before the first flush. Stage 8.11 targets the visible transfer period, not that outlier.

- Bulk copy each strip from PSRAM into internal DMA RAM, then byte-swap the copy in internal RAM. Optimize the conversion function with GCC O2 independent of the project's build optimization level. Caller data stays native and unchanged.
- Split the existing 41,000-byte scratch into two 20,500-byte aligned slots, alternating them during large synchronous draws. Prepare the next slot while DMA owns the previous one. Drain before submitting a new slot; drain at the end. This is 24 even full-width rows per transfer (21 transfers total for 502 rows), vs 50 rows and 11 transfers before. Exactly 411,640 bytes per complete frame. Small synchronous and partial async draws still use the original scratch capacity. No additional DMA memory or PSRAM draw memory.
- No change to 40 MHz QSPI (minimum theoretical payload time 20.58 ms), no awake-screen blanking, no panel frame synchronization. The gain is not guaranteed: more strip submissions incur additional overhead, and target memcpy performance is not measured. `pipeline_full_transfer=false` in `hardware/CO5300/CO5300.cpp` restores sequential transfer for comparison, retaining the new conversion.
- Full-frame rendering, partial fallback, CPU boost and blank wake reuse are unchanged. Existing logs remain available; `inflight<=` now includes overlapping conversion and is not wire time. Compare `flush_phase` first, then `convert`, `wall`, and visual appearance. Do not add inflight time to the other timing columns.

Expected startup line: `CO5300: Full-frame transport: pipelined, scratch=41000 bytes, slot=20500 bytes`.

## Log changes

`esp_log_level_set("co5300_spi", ESP_LOG_WARN)` before panel initialization suppresses routine brightness logs and other INFO-level messages for that exact driver tag. Warnings/errors and `CO5300` wrapper logs remain. ESP-IDF dynamic per-tag log levels must be enabled (`CONFIG_LOG_DYNAMIC_LEVEL_CONTROL=y` and non-None tag level implementation, normally defaults). No managed-component edits.

Sensor names derive from the existing firmware's symbolic Bosch definitions. Expected output:

```text
BHI260AP: Virtual sensor Wrist tilt gesture enabled
BHI260AP: Virtual sensor Step counter enabled
```

The other six configured definitions are named Activity recognition, Stationary detection, Significant motion, Device orientation, Accelerometer, and Gyroscope. Enable/disable logs show names; unexpected sensor/frame warnings retain numeric IDs alongside names. No sensor ID, rate, frame size, mask, or feature behavior change.

## Validation and acceptance

The actual edited CO5300 driver and RGB565 conversion compile against SDK mocks using C++17, O2, strict warnings and UBSan. Eight driver scenarios passed (full-frame ordered byte delivery, alternating slot integrity, repeated wake, allocation failure, submission failure, recoverable and persistent drain errors, async ownership/brightness/sleep, invalid area and small sync transfer). Fourteen existing LVGL/conversion mock scenarios and one System/VBUS configuration scenario passed again. Sensor patch tests verify all names, preserved numeric IDs in warnings, idempotency, CRLF handling and no modification on mismatch using exact baseline excerpts. Reproduce in an existing checkout with `bash tests/host/run.sh` (g++/Python required). Mock tests are not an ESP-IDF build, real DMA/PSRAM benchmark, complete sensor-driver compile, or hardware regression. Native ESP-IDF build and watch testing remain pending.

Flash and switch repeatedly between Main/Info/Charging screens. Compare the Stage 8.10 `flush_phase` ~74 ms with the new results; observe progressive drawing, correct colors, sensor names, brightness transitions and sleep/wake. Verify USB, BLE, LoRa and power behavior as before. If remaining progressive drawing is unacceptable, investigate panel synchronization availability or a deliberately brief panel-blanking A/B test; neither is included by default.
