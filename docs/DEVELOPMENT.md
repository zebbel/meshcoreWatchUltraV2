# Development guide

## Checkout and build

Use the V2 repository with ESP-IDF 6.1.1, ESP32-S3 target, existing `sdkconfig`, `sdkconfig.defaults`, partition table and pinned submodules. Do not silently update dependencies or recreate the SDK configuration. Stage 6.1 adds the exact `espressif/esp_lcd_co5300==2.2.0` managed dependency (including its declared transitive dependency); leave IDF Component Manager enabled and permit initial registry retrieval. Review the resolved lockfile from the real build. Stage 6.4 uses the pinned official Bosch Git submodule (see [BHI260AP](BHI260AP.md)). Stage 6.5 adds the exact `lvgl/lvgl==9.5.0` managed dependency to match EEZ and adds LVGL settings to `sdkconfig.defaults`. See [LvglPort](LvglPort.md) for existing-config handling; preserve the real `sdkconfig` and `dependencies.lock` and never edit managed sources. `git submodule status` should show the pins documented in [MeshCorePort](MeshCorePort.md). Initialize registered submodules on a new clone with `git submodule update --init --recursive`.

```powershell
idf.py fullclean
idf.py reconfigure
idf.py build
idf.py flash monitor
```

The current published baseline uses the compile-time `storage_config::write_interval_seconds` in `MeshCoreStorageConfig.h` (600 s); the old CMake override is not part of this baseline. Stage 5.3 does not change that policy. No alternative firmware entry point, development-only compile definitions, synthetic packet injection, verification worker or test scripts remain in the published production tree. The local 4.7 consumer exception has ended; the user-published 4.7 tree at `bce0a6a` contains the restored production WatchUI coordinator. Stage 5 production deliveries contain no smoke consumer; do not install the earlier optional 5.1 overlay. If previously used, restore the ordinary WatchUI files before publication. `main.cpp` must remain a layer-only coordinator. Use a fullclean for the final 4.7 production build to remove old checker objects and build metadata; ordinary incremental builds can use `idf.py build`.

Do not erase NVS, format SD, re-pair unnecessarily or alter saved configuration during a normal startup check. Preserve actual SDK startup and driver errors. Use a valid local radio profile; do not infer regulatory compliance from a build.

## Workflow

1. Agree the next milestone and scope; develop on the current user-published source and accepted local overlays. Ask before unapproved technical/architectural decisions affecting behavior, power, API, memory or dependencies. The designer project, generated sources and WatchUI application logic belong to the user.
2. Keep changes confined to the owning component; explicit CMake source lists, narrow dependencies and public value interfaces. Prefer existing abstractions and native upstream algorithms over duplicate implementations.
3. Run relevant host checks externally. Keep any explicitly agreed temporary target consumers out of the production tree after the milestone. Do not insert permanent test hooks, alternate entry points or guarded verification modes. Report host simulations and real target builds separately; no inference of physical coverage. Retain normal bounds checks, crypto verification, actual register checks, status counters and errors.
4. Provide a ZIP containing complete changed files in their repository-relative paths and a precise list of any obsolete files to remove. A ZIP does not delete old files. Never overwrite unrelated hardware or persistent data.
5. Update the actual architecture/component contract, decisions and roadmap with each accepted milestone. Historical test results may be recorded as evidence, not as instructions to rebuild removed code.
6. Only the user updates GitHub unless explicitly authorizing another action. No automatic commit, push, merge, PR or publish. Increment release version only for an authorized release.

## Code and safety conventions

Use C++17-compatible native interfaces, explicit `esp_err_t` failures and no hidden resource ownership. Short mutex regions protect copied state only. No driver I/O, arbitrary callbacks, waiting on another task or LVGL from owner snapshot locks. Use task-safe APIs for tasks, dedicated ISR notification for interrupts. Check status and queue return values; accepted work and terminal success differ. Use monotonic deadlines and bounded budgets, preserve the native mandatory final CAD. Never log credentials, identity secrets, channel keys or raw private payloads. Application-owned sensitive buffers are wiped on release; SDK memory is managed by the SDK. No unapproved storage schema changes or security relaxation.

## Progress and evidence

Current baseline and limitations: [MeshCoreProductionBaseline](MeshCoreProductionBaseline.md). All implemented 4.7 increments passed their target checks (40/40 total); 4.7.4 is deferred. The cleanup overlay restores WatchUI and removes obsolete checker procedures. Ordinary clean startup was not separately supplied. The user skipped 4.8; proceed with [Stage 5 GPS acquisition](GPSService.md) on `bce0a6a`. 5.1–5.3 ordinary startups confirmed. 5.3 adds persisted acquisition settings, standard companion variables and authenticated local CLI. 5.4 integrates eligible GPS position selection for explicit MeshCore operations. Use ordinary build/startup for the development gate, no target checker. User deferred physical GPS tests due to lack of reception at the PC; exercise normal acquisition and position sharing later using [GPSService](GPSService.md) instructions. Preserve SD data, and allow ordinary settings save to complete before checking reboot persistence. See [MeshCoreApplicationAPI](MeshCoreApplicationAPI.md) for the application contract. Do not reintroduce removed development sources just to repeat earlier checks.

### Stage 6.2

Baseline `8381773` (6.1 published). Native CST9217 requires no new managed dependency. Keep `dependencies.lock` tracked and `/managed_components/` ignored. Normal `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`; no erase. Check ordinary touch identity/mode log and MeshCore ready. Display remains dark until later WatchUI integration. Preserve user-maintained designer/export/application files. See [CST9217](CST9217.md) and [ROADMAP](ROADMAP.md).

### Stage 6.5

Baseline `9998bbf`, Stage 6.4 published and native sensor initialization confirmed. Apply the source ZIP at the repository root; no deletion or submodule registration needed. Use normal `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`; LVGL must resolve to 9.5.0. No user-authored EEZ files in the overlay. The display stays off, no task or input consumer until Stage 6.6. Verify `LvglPort: Ready` and the existing BHI260AP/MeshCore ready logs; keep functional tests deferred as agreed. See [LvglPort](LvglPort.md) for the approved memory/transport design and host evidence.

### Combined 6.6/6.7

See [WatchUI](WatchUI.md) for build configuration, application hooks and validation. Enable Montserrat 20/28/30 in the existing sdkconfig; defaults alone do not override existing values. The user-published 6.5 baseline is `208ec611`. No changes to user-maintained designer/export files, no additional dependency or files to delete. Run normal build/flash/monitor, verify the existing main screen and ordinary MeshCore startup. Do not erase NVS or format SD.


### Stage 7 installation and validation

Baseline `5a81bc4` (combined 6.6/6.7 user-published, native/visual accepted). Extract the repository-relative source ZIP at the repository root, replacing the included files against the exact baseline. Preserve any overlapping local work first. No Git patch or file deletion is required. No SDK config, dependency, generated source or user application changes. `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`; no erase. See [PowerService](PowerService.md) for shutdown and measurement plan. Ordinary startup is safe to check while USB connected. Do not invoke real shutdown, forced emergency cutoff or destructive lifecycle operations until backed-up test data and a battery-only test setup are explicitly available.
