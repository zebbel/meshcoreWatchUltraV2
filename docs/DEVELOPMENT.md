# Development guide

## Checkout and build

Use the V2 repository with ESP-IDF 6.1.1, ESP32-S3 target, existing `sdkconfig`, `sdkconfig.defaults`, partition table and pinned submodules. Do not silently update dependencies or recreate the SDK configuration. `git submodule status` should show the pins documented in [MeshCorePort](MeshCorePort.md). Initialize registered submodules on a new clone with `git submodule update --init --recursive`.

```powershell
idf.py fullclean
idf.py -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

The storage interval is an ordinary production configuration (positive seconds; default 1800). No alternative firmware entry point, development-only compile definitions, synthetic packet injection, verification worker or test scripts remain in the published production tree. The local 4.7 consumer exception has ended; the production WatchUI coordinator is restored. `main.cpp` must remain a layer-only coordinator. Use a fullclean for the final 4.7 production build to remove old checker objects and build metadata; ordinary incremental builds can use `idf.py build`.

Do not erase NVS, format SD, re-pair unnecessarily or alter saved configuration during a normal startup check. Preserve actual SDK startup and driver errors. Use a valid local radio profile; do not infer regulatory compliance from a build.

## Workflow

1. Agree the next milestone and scope; develop on the current user-published source and accepted local overlays.
2. Keep changes confined to the owning component; explicit CMake source lists, narrow dependencies and public value interfaces. Prefer existing abstractions and native upstream algorithms over duplicate implementations.
3. Run relevant host checks externally. Keep any explicitly agreed temporary target consumers out of the production tree after the milestone. Do not insert permanent test hooks, alternate entry points or guarded verification modes. Report host simulations and real target builds separately; no inference of physical coverage. Retain normal bounds checks, crypto verification, actual register checks, status counters and errors.
4. Provide a ZIP containing complete changed files in their repository-relative paths and a precise list of any obsolete files to remove. A ZIP does not delete old files. Never overwrite unrelated hardware or persistent data.
5. Update the actual architecture/component contract, decisions and roadmap with each accepted milestone. Historical test results may be recorded as evidence, not as instructions to rebuild removed code.
6. Only the user updates GitHub unless explicitly authorizing another action. No automatic commit, push, merge, PR or publish. Increment release version only for an authorized release.

## Code and safety conventions

Use C++17-compatible native interfaces, explicit `esp_err_t` failures and no hidden resource ownership. Short mutex regions protect copied state only. No driver I/O, arbitrary callbacks, waiting on another task or LVGL from owner snapshot locks. Use task-safe APIs for tasks, dedicated ISR notification for interrupts. Check status and queue return values; accepted work and terminal success differ. Use monotonic deadlines and bounded budgets, preserve the native mandatory final CAD. Never log credentials, identity secrets, channel keys or raw private payloads. Application-owned sensitive buffers are wiped on release; SDK memory is managed by the SDK. No unapproved storage schema changes or security relaxation.

## Progress and evidence

Current baseline and limitations: [MeshCoreProductionBaseline](MeshCoreProductionBaseline.md). All implemented 4.7 increments passed their target checks (40/40 total); 4.7.4 is deferred. The cleanup overlay restores WatchUI and removes obsolete checker procedures. Confirm ordinary startup using the build commands above, then proceed to [4.8 headless application regression](ROADMAP.md). See [MeshCoreApplicationAPI](MeshCoreApplicationAPI.md) for the application contract. Do not reintroduce removed development sources just to repeat earlier checks.
