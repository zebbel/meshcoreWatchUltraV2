# Development and build guide

[Documentation home](README.md) · [Project README](../README.md) · [EEZ integration](watch_ui/EEZ.md)

## Requirements and checkout

Use LilyGO T-Watch Ultra / ESP32-S3, ESP-IDF **6.1.1**, existing [sdkconfig](../sdkconfig), [sdkconfig.defaults](../sdkconfig.defaults), partition table and dependency lock. Use a genuine Git checkout, not a GitHub download archive (archives cannot record submodule gitlinks). Existing local repository with user-authored files is the normal development target.

| Dependency | Pinned version |
| --- | --- |
| [MeshCore upstream](https://github.com/meshcore-dev/MeshCore/tree/75b04ef06def54b348400cb1b138afb6749ffd4f) | `75b04ef06def54b348400cb1b138afb6749ffd4f` |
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

All default options belong to repository source, not local cache values or custom build arguments. Root CMake applies private `-O2` to LVGL after `project()`; global optimization/assertions stay unchanged. Display clock and diagnostic TE enable are in `hardware/CO5300/include/CO5300.h`; current display defaults and 40 MHz rollback are in [CO5300](hardware/CO5300.md). Detailed per-refresh logging is off by default; enable `log_refresh_timings` in `watch_ui/LvglPort/LvglPort.cpp` only for measured investigations. No obsolete A/B renderer or direct-PSRAM DMA options remain. Restore diagnostic settings in source before ordinary deployment.

## Troubleshooting pinned dependencies

```powershell
git submodule status
git ls-files --stage third_party/BHI2xy_SensorAPI
git -C third_party/BHI2xy_SensorAPI status --short
```

Missing checkout is handled at CMake configure if the gitlink is present. If a tracked file such as LICENSE was manually deleted, build rejects the dirty checkout instead of silently restoring it. Inspect/preserve local work before repair. Missing/conflicted gitlink is an error; use correct Git checkout. Initial network or credentials failure: resolve the Git error and rerun configure. Do not use `git submodule update --remote` or destructive cleanup. For older source-overlay migration only see the pinned registration instructions in [legacy BHI260AP](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/BHI260AP.md).

## Component and application development

- Keep `main/main.cpp` layer-only. Register explicit component sources/dependencies. Use owning component and documented public APIs; no direct access to private runtime state.
- Use C++17-compatible interfaces and real `esp_err_t` errors, monotonic deadlines, bounded queues and copied state. Distinguish accepted/executed/delivered.
- Preserve native final CAD, identity/security validation and data schemas; never log private keys/PINs/raw private payloads. Do not erase unrelated data.
- EEZ designer, generated export and `watch_ui/application/` logic are user-owned. Add application sources in `watch_ui/application/sources.cmake`; they compile into the existing WatchUI component. Generated C sources are discovered automatically at configuration time; run `idf.py reconfigure` after adding/removing generated files. Keep only the current export in the generated directory. The old comment-only `watch_ui/watch_ui/WatchApplication.cpp` was removed in Stage 8.7; retain `WatchApplication.h`. See [framework cleanup](watch_ui/Regression.md). No permanent checker/test task or alternate compile mode.
- Agree significant technical choices before implementation. Deliver complete changed/new repository-relative files in ZIP, not Git patches. Preserve existing functionality and report checks and limitations. Explicitly list any required local deletions (ZIP extraction cannot delete files). Only publish/commit/push/merge or create PR when explicitly authorized; increment release version only on authorized release.
- Keep current documentation in organized reference folders; record decisions, implementation history and actual validation separately under [history](history/README.md).

## Continuing development

Read [WATCH_UI_STAGE8.md](WATCH_UI_STAGE8.md) and [ROADMAP.md](ROADMAP.md) from the current user-published GitHub baseline before each increment. They record approved requirements, unresolved decisions, implementation progress, host regression, target acceptance and publication separately. User-published Stage 8.15 (`8e51b1ba`) is the baseline for the 8.16 cleanup; review [display history](history/DisplayPerformance.md#stage-816--cleanup) for exact local README deletions, evidence and normal verification. SD-backed image loading is deferred until a real application needs it. Stage 8.16 cleanup is user-published at `9b4ebf5`. Stage 9.1 adds [battery-session diagnostics](hardware/PowerDiagnostics.md) before any policy changes. The hidden `MESHCORE_POWER_DIAGNOSTICS` Kconfig default is source-controlled and selects `PM_LIGHT_SLEEP_CALLBACKS`; normal `idf.py build` regenerates the SDK configuration. Review the generated `sdkconfig` changes before publication. No machine-specific flags are needed. Changing the component default to `n` compiles out collection; the selected SDK callback option can remain enabled in saved `sdkconfig` until reset, but the firmware registers no diagnostic callback when disabled. Preserve working wake/communication and safety behavior until evidence justifies an agreed change.

## Acceptance policy

Stages 1–8.16 are user-published. Native build/startup at Stage 7 and Stage 6 visible EEZ main screen confirmed. User explicitly deferred earlier physical tests. Do not equate mocked checks, startup or register readback with physical shutdown, sleep residency, RF delivery or sensor accuracy. Investigate actual defects when observed. Stage 8.14 dirty-band and TE edges and Stage 8.15 requested clock startup were measured; long-term optical and electrical behavior, actual power and previously deferred tests are not established. See [Validation](history/Validation.md) and [display history](history/DisplayPerformance.md). No separate Stage 8.16 native result supplied. Stage 9.1 initial native startup passed but report capture failed. The revised host tests and diagnostic boundaries are described in [PowerDiagnostics](hardware/PowerDiagnostics.md); revised native build and measurements remain pending.

Original development-era guide remains available in the [pinned published baseline](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/DEVELOPMENT.md). For application work see [Input](watch_ui/Input.md), [Application guide](watch_ui/ApplicationDevelopment.md) and [Application flow](watch_ui/ApplicationFlow.md); keep generated EEZ sources unchanged and do not add a competing input driver/polling task.
