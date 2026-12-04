# Development and build guide

[Documentation home](README.md) · [Project README](../README.md) · [EEZ integration](watch_ui/EEZ.md)

## Requirements and checkout

Use LilyGO T-Watch Ultra / ESP32-S3, ESP-IDF **6.1.1**, existing [sdkconfig](../sdkconfig), [sdkconfig.defaults](../sdkconfig.defaults), partition table and dependency lock. Use a genuine Git checkout, not a GitHub download archive (archives cannot record submodule gitlinks). Existing local repository with user-authored files is the normal development target.

| Dependency | Pinned version at Stage 7 |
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
- EEZ designer, generated export and `watch_ui/application/` logic are user-owned. Add application sources in `watch_ui/application/sources.cmake`; they compile into the existing WatchUI component. Generated C sources are discovered automatically at configuration time; run `idf.py reconfigure` after adding/removing generated files. Keep only the current export in the generated directory. The old comment-only `watch_ui/watch_ui/WatchApplication.cpp` is not compiled and Stage 8.7 removes it locally; retain `WatchApplication.h`. See [cleanup instructions](watch_ui/Regression.md). No permanent checker/test task or alternate compile mode.
- Agree significant technical choices before implementation. Deliver complete changed/new repository-relative files in ZIP, not Git patches. Preserve existing functionality and report checks and limitations. Only publish/commit/push/merge or create PR when explicitly authorized; increment release version only on authorized release.
- Keep current documentation in organized reference folders; record decisions, implementation history and actual validation separately under [history](history/README.md).

## Stage 8 continuation

Read [WATCH_UI_STAGE8.md](WATCH_UI_STAGE8.md) from the current user-published GitHub baseline before each increment. It records approved requirements, unresolved decisions, implementation progress, host regression, target acceptance and publication separately. Stage 8.1 added explicit display API and user-owned normal policy; it is native-build/startup verified and published at `fc94648`. Stage 8.2 adds the bounded [event system](watch_ui/Events.md), and is native-build/startup verified and user-published at `c972ea3`. Stage 8.3 adds [application timers](watch_ui/Timers.md), preserving the user-published 5-second timeout and removing the fixed application/EEZ tick and old policy deadline hook. Stage 8.3 is native-startup verified and user-published at `4adefb4`. Stage 8.4 adds [screen classes and a unified EEZ/C++ navigation gateway](watch_ui/Screens.md), static registrations, screen-owned timers/subscriptions and lifecycle callbacks. Snapshot reconciliation remains until the input migration. Use `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor` after applying the complete source ZIP. Do not remove the temporary hooks until the corresponding migration increments.

## Acceptance policy

Stages 1–7 are accepted for development and published. Native build/startup at Stage 7 and Stage 6 visible EEZ main screen confirmed. User explicitly deferred further physical tests; no new tests are required as a gate for Stage 8. Investigate actual defects when observed. Do not equate mocked checks, startup or register readback with physical shutdown, sleep residency, RF delivery or sensor accuracy. See [Validation](history/Validation.md).

Original development-era guide remains available in the [pinned published baseline](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/DEVELOPMENT.md).

Stage 8.5 adds [Input.h and the input guide](watch_ui/Input.md). Keep generated EEZ sources unchanged, use the public input API and user-owned policy; do not add a competing input driver/polling task. The WatchUI component now references the existing Scheduler for the Main-side BOOT hold deadline. Native validation and known wrist-wake limitations are in the living specification.
