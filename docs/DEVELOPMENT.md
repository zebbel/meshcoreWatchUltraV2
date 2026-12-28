# Development and build guide

[Manual home](README.md)

[Project README](../README.md) · [EEZ integration](watch_ui/EEZ.md)

## Requirements and checkout

Use LilyGO T-Watch Ultra / ESP32-S3, ESP-IDF **6.1.1**, existing [sdkconfig](../sdkconfig), [sdkconfig.defaults](../sdkconfig.defaults), partition table and dependency lock. Use a genuine Git checkout, not a GitHub download archive (archives cannot record submodule gitlinks). Existing local repository with user-authored files is the normal development target.

| Dependency | Pinned version |
| --- | --- |
| [MeshCore upstream](https://github.com/meshcore-dev/MeshCore/tree/a2921870ce519bc05db29e1a8aa6d717ba19624c) | `a2921870ce519bc05db29e1a8aa6d717ba19624c` |
| [Monocypher](https://github.com/LoupVaillant/Monocypher/tree/0d85f98c9d9b0227e42cf795cb527dff372b40a4) | `0d85f98c9d9b0227e42cf795cb527dff372b40a4` |
| [Bosch BHI2xy SensorAPI](https://github.com/boschsensortec/BHI2xy_SensorAPI/tree/177681d120ac42760c9f19505697ccd5c7103e87) | `177681d120ac42760c9f19505697ccd5c7103e87` |
| ESP-IDF Component Manager `espressif/esp_lcd_co5300` | 2.2.0 |
| ESP-IDF Component Manager `lvgl/lvgl` | 9.5.0 |
| ESP-IDF Component Manager `espressif/esp_tinyusb` | 3.0.1 |

Do not change these dependency pins silently. Root [CMakeLists.txt](../CMakeLists.txt) invokes [EnsureSubmodules.cmake](../cmake/EnsureSubmodules.cmake) before component discovery. Gitlinks from the index define required versions; initialize missing and correct clean mismatched checkouts automatically. No force/reset/clean/staging/publishing. Dirty or untracked sources, conflicts or missing gitlinks abort. Ignored files also prevent automatic revision change. Existing ready checkouts need no network for Git dependencies; registry packages may need initial retrieval. Bosch separately verifies exact commit, original input files and immutable Klio binary (123696 bytes, Git blob `a52c74b660e476300a7068e101ca6b20592d9430`). See [motion driver](hardware/BHI260AP.md).

## Build and flash

Open the ESP-IDF environment in project root. Retain the actual SDK settings (defaults do not override existing config). Existing EEZ export requires Montserrat 20/28/30 and LVGL 9.5.0 with Flow disabled. See [EEZ](watch_ui/EEZ.md).

```powershell
idf.py build
idf.py flash monitor
```

If CMake configuration must be rerun (dependency check, new export or CMake changes):

```powershell
idf.py reconfigure
idf.py build
```

The component manager regenerates the dependency lock when a manifest changes; do not hand-edit hashes or upgrade existing pins. USB storage requires MSC enabled, async I/O enabled, the 4096-byte MSC buffer and TinyUSB CDC disabled in the active `sdkconfig`; the native Serial/JTAG console remains enabled. See [USBStorageService](services/USBStorageService.md).

Use `idf.py fullclean` only when a clean build is needed, then build. Normal incremental builds do not need fullclean. Do not erase flash/NVS, format SD or change radio profile to fix a routine build error. Preserve `dependencies.lock`, managed component sources, existing partitions and SDK settings. No alternate test build/entry point.

All default options belong to repository source, not local cache values or custom build arguments. Root CMake applies private `-O2` to LVGL after `project()`; global optimization/assertions stay unchanged. Display clock and diagnostic TE enable are in `hardware/CO5300/include/CO5300.h`; current display defaults and 40 MHz rollback are in [CO5300](hardware/CO5300.md). Use the sleep diagnostics service only when measurements are needed.

## Troubleshooting pinned dependencies

```powershell
git submodule status
git ls-files --stage third_party/BHI2xy_SensorAPI
git -C third_party/BHI2xy_SensorAPI status --short
```

Missing checkout is handled at CMake configure if the gitlink is present. If a tracked file such as LICENSE was manually deleted, build rejects the dirty checkout instead of silently restoring it. Inspect/preserve local work before repair. Missing/conflicted gitlink is an error; use correct Git checkout. Initial network or credentials failure: resolve the Git error and rerun configure. Do not use `git submodule update --remote` or destructive cleanup.

## Contact capacity

Change only `max_contacts` in `meshcore/MeshCoreStorage/include/MeshCoreStorageConfig.h` (default 510). Use an even decimal integer from 2 to 510; companion v14 encodes half the capacity in one byte. MeshCorePort CMake reads that declaration and propagates `MAX_CONTACTS` publicly; the header is a configure dependency. Run `idf.py reconfigure` and `idf.py build` after changing capacity. The eight upstream anonymous slots are additional to the configured permanent contact count. Existing SD records require no migration. Do not reduce capacity below the existing stored contact count.

## Component and application development

- Keep `main/main.cpp` layer-only. Register explicit component sources/dependencies. Use owning component and documented public APIs; no direct access to private runtime state.
- Use C++17-compatible interfaces and real `esp_err_t` errors, monotonic deadlines, bounded queues and copied state. Distinguish accepted/executed/delivered.
- Preserve native final CAD, identity/security validation and data schemas; never log private keys/PINs/raw private payloads. Do not erase unrelated data.
- EEZ designer, generated export and `watch_ui/application/` logic are user-owned. Add application sources in `watch_ui/application/sources.cmake`; they compile into the existing WatchUI component. Generated C sources are discovered automatically at configuration time; run `idf.py reconfigure` after adding/removing generated files. Keep only the current export in the generated directory. Retain the public application hooks in `WatchApplication.h`. No permanent checker/test task or alternate compile mode.
- Agree significant technical choices before implementation. Deliver complete changed/new repository-relative files in ZIP, not Git patches. Preserve existing functionality and report checks and limitations. Explicitly list any required local deletions (ZIP extraction cannot delete files). Only publish/commit/push/merge or create PR when explicitly authorized; increment release version only on authorized release.
- Keep the manual aligned with current firmware; do not add development journals or migration logs.

## Required sleep configuration

The saved `sdkconfig` must match the checked power policy in [System](hardware/System.md).

```text
CONFIG_PM_ENABLE=y
CONFIG_FREERTOS_USE_TICKLESS_IDLE=y
CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION=y
CONFIG_FREERTOS_HZ=100
CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP=2
CONFIG_PM_SLP_IRAM_OPT=y
CONFIG_PM_RTOS_IDLE_OPT=y
CONFIG_ESP_TIMER_IN_IRAM=y
CONFIG_PM_LIGHT_SLEEP_CALLBACKS=y
# CONFIG_PM_PROFILING is not set
# CONFIG_ESP_TIMER_PROFILING is not set
```

The callbacks facility allows opt-in diagnostics registration at runtime. SDK PM and esp_timer profiling stay disabled.

## Regression checklist

Use the normal native ESP-IDF build and real watch; no alternative firmware or simulated SDK. Test relevant behavior after each change, preserving existing SD and NVS data.

- Boot on battery and charging; inspect initialization errors and actual SD, LoRa, Bluetooth and UI readiness.
- Verify smartphone pairing/reconnect, contacts/channels, send and receive private/channel messages, and operation during display sleep.
- Verify touch/wrist/BOOT wake, Info/Main, all menu destinations, correct fonts (including charging percentage), overlay, touch arbitration, timeouts, brightness and persistent settings.
- Verify GPS off, periodic fix/timeout, saved continuous mode and on-demand mode. On-demand standby is white with quiet UART; opening GPS resumes streaming. One-shot and time sync must work independently of the visible screen. Check stale-fix handling.
- Enable sleep diagnostics, let the panel sleep on battery, wake, inspect counters and lock page, reset and disable. Check charging/USB exclusion, no periodic diagnostic wake, and ordinary sleep behavior.
- Verify battery-only shutdown, Cancel and external/unknown-power veto; never deliberately defeat independent hardware cutoff or power interlocks.
- Read build/monitor output and review changed files and documentation links before publishing. Report actual test results and limitations. Register readback or a successful build alone does not establish physical behavior, RF delivery, current draw or sleep residency.
