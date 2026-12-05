# Stage 8.13 — LVGL compiler optimization

Baseline: user-published `zebbel/meshcoreWatchUltraV2` main, commit
`86c00eeb2aaaa433ca16f2e52753272c2c440294`. Production overlay only.

## Scope

- Compile only the pinned LVGL 9.5.0 managed component with `-O2` unconditionally.
  The existing global `sdkconfig` optimization, assertions and dependencies
  remain unchanged. `target_compile_options(... PRIVATE -O2)` is applied
  after `project()` to the resolved component library.
- Remove the obsolete 80–160 MHz text from the PowerService ready log.
  The System log remains the authority for the configured frequency range.
  No power-service logic changed.
- Preserve the working 8.12 A path: RGB565_SWAPPED, internal DMA scratch,
  direct PSRAM DMA disabled, 40 MHz QSPI, full-frame render and CPU boost.
- No changes to the logo, EEZ project/export, application behavior, LoRa,
  Bluetooth, sensors or SD handling. No tests, mocks or patch scripts in ZIP.

## Install and compare

Extract at the existing repository root. Overwrite included files only.

```
idf.py build
idf.py flash monitor
```

Expected CMake configure message: `Stage 8.13: LVGL compiler optimization -O2`
(with the managed component target name appended).

Inspect `build/compile_commands.json`: LVGL source commands should end their
optimization flag sequence with `-O2`. Other components retain the SDK
optimization. Assertions must remain enabled as in the previous build.

Expected PowerService message:
`Ready: 30s mesh drain, battery-only confirmed shutdown; system power management unchanged`

Confirm normal boot, display colors, page switching, touch/buttons, wrist wake,
sleep/wake, charging brightness, LoRa, Bluetooth and SD storage. Compare the
same screens over several repeats under similar USB, brightness, and workload
conditions. Keep the logo unchanged between builds for a controlled comparison.
The 8.12 A baseline from six samples: wall 67.98–201.67 ms; before_flush
41.61–175.19 ms; flush_phase 26.37–28.99 ms; convert=0; direct_bytes=0.
Compare `before_flush` primarily, plus total wall and `flush_phase`. Faster
rendering is the goal, not a guaranteed optical or battery-life improvement.

The optimization is defined directly in the repository's root CMakeLists.txt.
No extra build parameters, environment variables or machine-local settings
are required. An old cached optimization option cannot change this policy.
For a deliberate A/B comparison, use a separate source revision containing
the desired compiler policy rather than a local build switch.

## SD-card image idea (not implemented)

The existing SD API supports a consumer request, an exclusive filesystem
Session, and release. A separate future implementation can read a validated
asset from `/sdcard` into bounded PSRAM, close all file handles/session,
release its consumer, then expose a stable LVGL image descriptor in the UI
owner task. Prefer a display-sized preconverted LVGL-compatible image or a
validated pixel payload; do not decode or read the file on each redraw.
Keep the backing memory alive while LVGL uses it. Handle missing/removed cards,
invalid format/dimensions, allocation/read failures, and contention with
MeshCore storage. A fallback placeholder and an explicit reload policy are
needed. No always-on SD mount and no SD session spanning drawing or other SPI
access. EEZ integration should be explicit and separate from this increment.

## Verification

Five modified baseline files matched the corresponding GitHub blob SHA-1s
before editing (root CMakeLists, PowerService source and three documents).
The PowerService diff is exactly one log-string replacement. Revised host CMake builds using mock IDF registration check clean and
reconfigured build directories, including stale ON/OFF cache values.
The checks verify that LVGL C/C++ sources receive -O2 after -Og and that
unrelated components retain -Og; mock assertions remain enabled. These are
build-configuration checks, not a native ESP-IDF build or full watch regression.
No ESP-IDF toolchain was available in the host environment. Actual managed
component resolution, target flag order, image output, performance and power
consumption remain to be verified on hardware.

No GitHub writes, commits or release. The user publishes the verified stage.
