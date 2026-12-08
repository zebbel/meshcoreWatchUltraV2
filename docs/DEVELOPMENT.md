# Development and build guide

[Documentation home](README.md) · [Project README](../README.md) · [EEZ integration](watch_ui/EEZ.md)

## Requirements and checkout

Use LilyGO T-Watch Ultra / ESP32-S3, ESP-IDF **6.1.1**, existing [sdkconfig](../sdkconfig), [sdkconfig.defaults](../sdkconfig.defaults), partition table and dependency lock. Use a genuine Git checkout, not a GitHub download archive (archives cannot record submodule gitlinks). Existing local repository with user-authored files is the normal development target.

| Dependency | Pinned version |
| --- | --- |
| [MeshCore upstream](https://github.com/meshcore-dev/MeshCore/tree/a2921870ce519bc05db29e1a8aa6d717ba19624c) | `a2921870ce519bc05db29e1a8aa6d717ba19624c` |
| [Monocypher](https://github.com/LoupVaillant/Monocypher/tree/0d85f98c9d9b0227e42cf795cb527dff372b40a4) | `0d85f98c9d9b0227e42cf795cb527dff372b40a4` |
| [Bosch BHI2xy SensorAPI](https://github.com/boschsensortec/BHI2xy_SensorAPI/tree/177681d120ac42760c9f19505697ccd5c7103e87) | `177681d120ac42760c9f19505697ccd5c7103e87` |
| ESP-IDF Component Manager `espressif/esp_lcd_co5300` | 2.2.0 |
| ESP-IDF Component Manager `lvgl/lvgl` | 9.5.0 |

Do not change these dependency pins silently. Root [CMakeLists.txt](../CMakeLists.txt) invokes [EnsureSubmodules.cmake](../cmake/EnsureSubmodules.cmake) before component discovery. Gitlinks from the index define required versions; initialize missing and correct clean mismatched checkouts automatically. No force/reset/clean/staging/publishing. Dirty or untracked sources, conflicts or missing gitlinks abort. Ignored files also prevent automatic revision change. Existing ready checkouts need no network for Git dependencies; registry packages may need initial retrieval. Bosch separately verifies exact commit, original input files and immutable Klio binary (123696 bytes, Git blob `a52c74b660e476300a7068e101ca6b20592d9430`). See [Submodules](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/Submodules.md) and [motion driver](hardware/BHI260AP.md).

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

Use `idf.py fullclean` only when a clean build is needed, then build. Normal incremental builds do not need fullclean. Do not erase flash/NVS, format SD or change radio profile to fix a routine build error. Preserve `dependencies.lock`, managed component sources, existing partitions and SDK settings. No alternate test build/entry point.

All default options belong to repository source, not local cache values or custom build arguments. Root CMake applies private `-O2` to LVGL after `project()`; global optimization/assertions stay unchanged. Display clock and diagnostic TE enable are in `hardware/CO5300/include/CO5300.h`; current display defaults and 40 MHz rollback are in [CO5300](hardware/CO5300.md). Stage 11 removes retired per-refresh profiling and driver timing counters. No obsolete A/B renderer or direct-PSRAM DMA options remain. Restore diagnostic settings in source before ordinary deployment.

## Troubleshooting pinned dependencies

```powershell
git submodule status
git ls-files --stage third_party/BHI2xy_SensorAPI
git -C third_party/BHI2xy_SensorAPI status --short
```

Missing checkout is handled at CMake configure if the gitlink is present. If a tracked file such as LICENSE was manually deleted, build rejects the dirty checkout instead of silently restoring it. Inspect/preserve local work before repair. Missing/conflicted gitlink is an error; use correct Git checkout. Initial network or credentials failure: resolve the Git error and rerun configure. Do not use `git submodule update --remote` or destructive cleanup. For older source-overlay migration only see the pinned registration instructions in [legacy BHI260AP](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/BHI260AP.md).

## Contact capacity

Change only `max_contacts` in `meshcore/MeshCoreStorage/include/MeshCoreStorageConfig.h` (default 510). Use an even decimal integer from 2 to 510; companion v14 encodes half the capacity in one byte. MeshCorePort CMake reads that declaration and propagates `MAX_CONTACTS` publicly; the header is a configure dependency. Run `idf.py reconfigure` and `idf.py build` after changing capacity. The eight upstream anonymous slots are additional to the configured permanent contact count. Existing SD records require no migration. Do not reduce capacity below the existing stored contact count.

## Component and application development

- Keep `main/main.cpp` layer-only. Register explicit component sources/dependencies. Use owning component and documented public APIs; no direct access to private runtime state.
- Use C++17-compatible interfaces and real `esp_err_t` errors, monotonic deadlines, bounded queues and copied state. Distinguish accepted/executed/delivered.
- Preserve native final CAD, identity/security validation and data schemas; never log private keys/PINs/raw private payloads. Do not erase unrelated data.
- EEZ designer, generated export and `watch_ui/application/` logic are user-owned. Add application sources in `watch_ui/application/sources.cmake`; they compile into the existing WatchUI component. Generated C sources are discovered automatically at configuration time; run `idf.py reconfigure` after adding/removing generated files. Keep only the current export in the generated directory. The old comment-only `watch_ui/watch_ui/WatchApplication.cpp` was removed in Stage 8.7; retain `WatchApplication.h`. See [framework cleanup](watch_ui/Regression.md). No permanent checker/test task or alternate compile mode.
- Agree significant technical choices before implementation. Deliver complete changed/new repository-relative files in ZIP, not Git patches. Preserve existing functionality and report checks and limitations. Explicitly list any required local deletions (ZIP extraction cannot delete files). Only publish/commit/push/merge or create PR when explicitly authorized; increment release version only on authorized release.
- Keep current documentation in organized reference folders; record decisions, implementation history and actual validation separately under [history](history/README.md).

## Continuing development

Read [WATCH_UI_STAGE8.md](WATCH_UI_STAGE8.md) and [ROADMAP.md](ROADMAP.md) from the current user-published GitHub baseline before each increment. They record approved requirements, unresolved decisions, implementation progress, historical verification, target acceptance and publication separately. User-published Stage 8.15 (`8e51b1ba`) is the baseline for the 8.16 cleanup; review [display history](history/DisplayPerformance.md#stage-816--cleanup) for exact local README deletions, evidence and normal verification. SD-backed image loading is deferred until a real application needs it. Stage 8.16 cleanup is user-published at `9b4ebf5`. Stage 9.4 native acceptance is user-published at `7b04bd3`; Stage 9.6 removes the former collector and SDK profiling, retains all accepted sleep/shutdown/BLE/IRAM settings, and requires the one-time migration below. Preserve working wake/communication and safety behavior until evidence justifies an agreed change.

## Stage 9.6 migration from Stage 9.4

Baseline `7b04bd3d3abc08f94733c8e0b9f21c3270fa7e17`. Extract the changed/new source ZIP over this checkout. Because ZIP extraction cannot remove files, delete exactly the following retired paths locally (including tracked files in the old component directory):

```powershell
Remove-Item -Recurse -LiteralPath 'hardware/PowerDiagnostics'
Remove-Item -LiteralPath 'hardware/AXP2101/include/AXP2101PowerHistory.h','hardware/Bluetooth/include/BluetoothTiming.h'
```

The deleted component contained `CMakeLists.txt`, `Kconfig`, `PowerDiagnostics.cpp`, `SleepOpportunity.h` and `include/PowerDiagnostics.h`. Do not remove `docs/hardware/PowerDiagnostics.md` (historical record) or `hardware/System/Kconfig` (production IRAM selection). Delete only these retired paths, not other local files.

The archived overlay deliberately does not replace the large saved `sdkconfig`. In that file change exactly these three previously enabled options to their disabled forms:

```text
# CONFIG_PM_PROFILING is not set
# CONFIG_ESP_TIMER_PROFILING is not set
# CONFIG_PM_LIGHT_SLEEP_CALLBACKS is not set
```

The normal ESP-IDF reconfigure discards obsolete `CONFIG_MESHCORE_POWER_DIAGNOSTICS`, `CONFIG_MESHCORE_POWER_SDK_PROFILING` and `CONFIG_MESHCORE_POWER_TEST_IDLE_TICKS` (or remove their old lines in the saved file). Retain `CONFIG_MESHCORE_PM_FAST_PATH=y`, `CONFIG_PM_SLP_IRAM_OPT=y`, `CONFIG_PM_RTOS_IDLE_OPT=y`, `CONFIG_ESP_TIMER_IN_IRAM=y`, `CONFIG_FREERTOS_HZ=100`, `CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP=2`, `CONFIG_PM_ENABLE=y`, tickless idle and USB protection. Do not delete/regenerate the entire saved config, erase NVS, or change SDK defaults unrelated to power. Updated `sdkconfig.defaults` covers fresh checkouts. Source compile checks detect retained profiling or missing accepted production flags.

After the one-time source deletion and saved configuration edit, use the normal `idf.py build` and `idf.py flash monitor`. If a stale CMake cache still references removed files, run `idf.py fullclean`, then normal build/flash (no flash erase). Verify the `System: Production PM: 100 Hz, 20 ms idle threshold, SDK IRAM fast path enabled, profiling disabled` startup line and absence of `PowerDiag` startup/session/BOOT reports. Check normal startup, USB disconnect/reconnect, wall charger, send/receive, smartphone contact list/reconnect, wrist/touch/buttons, graceful battery-only cold-start shutdown and charging veto. No long battery tests or new current measurement required. Review Git diff including the seven deletions and regenerated saved `sdkconfig`; upload only after target verification. No alternate test build, test sources, patch scripts or release are delivered.

## Stage 10.1 dependency update

See [Stage 10 handover](https://github.com/zebbel/meshcoreWatchUltraV2/blob/78129ddf770861697f8d8234c309270e7ace37af/MESHCORE_V1_19_UPDATE_HANDOVER.md) for the exact local gitlink update, verification steps and pending target acceptance. The pin above applies after that update; no other dependency pin changes.

## Acceptance policy

From Stage 11 onward, no host-side tests, simulated hardware, test runners or SDK stubs. Review source, dependencies and build registration; validate with normal native ESP-IDF compilation and actual watch functionality. Keep historical evidence explicitly labeled and never treat it as current target acceptance. Deliver complete changed/new files in one source ZIP for this cleanup; no publication or version change without authorization.

Stages 1–8.16 are user-published. Native build/startup at Stage 7 and Stage 6 visible EEZ main screen confirmed. User explicitly deferred earlier physical tests. Do not equate mocked checks, startup or register readback with physical shutdown, sleep residency, RF delivery or sensor accuracy. Investigate actual defects when observed. Stage 8.14 dirty-band and TE edges and Stage 8.15 requested clock startup were measured; long-term optical and electrical behavior, actual power and previously deferred tests are not established. See [Validation](history/Validation.md) and [display history](history/DisplayPerformance.md). No separate Stage 8.16 native result supplied. Stage 9.2 Revision 7 and Stage 9.3.1 and 9.4 functional tests passed on target. Stage 9.6 was accepted and published; Stage 10 was subsequently published, with its remaining final target checks recorded in Validation. See [historical measurements](hardware/PowerDiagnostics.md). Electrical consumption and full-discharge tests are skipped by user.

Original development-era guide remains available in the [pinned published baseline](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/DEVELOPMENT.md). For application work see [Input](watch_ui/Input.md), [Application guide](watch_ui/ApplicationDevelopment.md) and [Application flow](watch_ui/ApplicationFlow.md); keep generated EEZ sources unchanged and do not add a competing input driver/polling task.
