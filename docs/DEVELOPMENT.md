# Development guide

## Repositories and environment

- New project: https://github.com/zebbel/meshcoreWatchUltraV2, branch `main`.
- Reference only: https://github.com/zebbel/meshcoreWatchUltra.
- Target: LilyGO T-Watch Ultra, ESP32-S3; ESP-IDF v6.1.1.
- Develop in a separate local project directory. Never patch the original project for this rebuild.
- Do not edit ESP-IDF managed dependencies, third-party upstream source or EEZ-generated source as part of routine application development.

## Workflow

1. Read ARCHITECTURE.md, DECISIONS.md and the current milestone in ROADMAP.md.
2. Discuss only the next component or milestone; agree requirements before implementation. Follow the MeshCore-first sequence in ROADMAP.md; do not implement deferred watch peripherals as prerequisites without an agreed dependency.
3. Implement a small, reviewable change in the new project. Reuse validated code selectively from the reference project where appropriate.
4. Build and test; document actual outcomes and blockers. Never claim hardware tests without hardware evidence.
5. Update architecture/decision records if a design decision is approved, and update roadmap progress.
6. Obtain explicit authorization before committing, pushing, merging, creating a pull request or publishing. Do not modify the original repository.

The user asked for a fresh source build, not local patch scripts. Deliver new components/source as agreed for the current milestone; do not generate migration patches unless explicitly requested later.

## Component conventions

Use ESP-IDF component boundaries. Each layer has a central coordinator with `init()` and `loop()`; internal hardware components have their own public headers and CMakeLists.txt. Components without periodic work do not need a loop. Declare explicit dependencies and keep headers focused. Use public APIs rather than reaching into another component's private state.

C++ conventions (existing project preferences, to be maintained): four spaces, snake_case functions and variables, compact control flow such as `if(condition){`, single-line expressions and calls where readable, useful comments for ownership or non-obvious hardware behavior. Avoid Hungarian notation. Example:

```cpp
namespace hardware::buttons {
    void loop(){
        if(button_pressed()){
            events::publish(ButtonPressed{ButtonId::boot});
        }
    }
}
```

Example is illustrative only; actual APIs will be defined during the appropriate milestone.

## Concurrency and events

Respect the four-task ownership model in ARCHITECTURE.md. No extra tasks or manual affinity without an agreed technical reason. Avoid blocking the main dispatcher. Use the same typed EventBus in every layer for discrete occurrences that need asynchronous notification. Pull ordinary current state through owner-provided thread-safe cached getters or coherent snapshots. Add event types only for actual notification needs. Use owner-context command processing when a direct API cannot safely execute in the caller's task. Use synchronized snapshots for cross-task state, mutexes for shared buses and bounded work per iteration. Do not invoke LVGL from hardware callbacks or ISR context. Never enqueue pointers to temporary objects. Check publication and queue failure paths according to the final bus API. The GPS implementation pins only its optional worker to one core for UART interrupt allocation/free ownership; this is a narrow technical implementation choice pending user review and hardware verification (D028), not a general change of D011.

## Build and local testing

Run in the new project's ESP-IDF environment, from the repository root:

```bash
idf.py --version
idf.py build
```

For a newly created project not yet targeting ESP32-S3, run `idf.py set-target esp32s3` first (this regenerates target configuration; do not run it unnecessarily). For authorized testing on a connected watch:

```bash
idf.py -p <PORT> flash monitor
```

Replace `<PORT>` with the actual serial port. Inspect `git status` and `git diff` before publishing. Use `idf.py fullclean` only when a clean rebuild is necessary. Record ESP-IDF version, target, revision, commands and results. Do not publish build outputs, local credentials, secrets or device-specific private keys.

## Testing expectations

At each milestone, test new functionality and prior completed behavior. Retain the isolated manual `HardwareVerification.cpp` and its explicit opt-in build configuration. Before GitHub upload remove test-only hooks, overrides, simulated events, diagnostics and dependencies embedded in production components (clarified D034). Internal checks outside delivered production source are permitted. Verify ESP-IDF compilation, serial startup and real device behavior on the watch. A build passing is not evidence that radio, BLE, sleep or display behavior works on hardware. Record optional component failure tests, task/queue behavior, and functional sleep/wake as available. Preserve existing reference behavior where relevant.

## Documentation ownership

- ARCHITECTURE.md: current design and responsibility boundaries.
- DECISIONS.md: agreed decisions and open questions.
- ROADMAP.md: milestone status and actual test results.
- DEVELOPMENT.md: workflow, coding, building and testing conventions.

Keep these files current with approved decisions. Mark proposals clearly rather than recording them as implemented. Do not require the user to remember the entire project plan to approve the next component.

## Main-task waiting

Main alone waits in Scheduler after dispatch. Components may request a Main pass with `scheduler::wake()` from task context; this is a coalescing wake signal, not a data channel. Declare `PRIV_REQUIRES Scheduler` for private use. Do not call Scheduler wait from a driver, callback or worker. Keep owner-task commands in their own queues/mailboxes; their concrete wakeup design will be introduced with each worker. Main-owned components with timed work must store absolute deadlines using `scheduler::now_us()` and submit their current deadline with `scheduler::request_deadline()` on every pass. Do not postpone a deadline on unrelated wakes. Disabled components submit nothing. No fixed polling fallback exists; workers wake Main after updating synchronized state and own their own waits. GPIO ISR handlers may use scheduler::wake_from_isr() as documented in Scheduler.h; no EventBus publication or I2C access in ISR context. Board installs the shared non-IRAM GPIO ISR service once. Drivers add/remove their own handlers and configure/disable their own wake pins; do not install or uninstall the global ISR service in a driver.

## System power configuration

Existing sdkconfig values override sdkconfig.defaults. Preserve the active configuration and run `idf.py menuconfig`. Search for and enable `PM_ENABLE`, `FREERTOS_USE_TICKLESS_IDLE`, and `USJ_NO_AUTO_LS_ON_CONNECTION` (enable PM first; dependent options may be hidden until then). Save and exit, then run `idf.py build`. All three CONFIG_ values must be `y`. System.cpp deliberately rejects builds with any missing option. The explicit USB Serial/JTAG driver dependency keeps its configuration available in minimal builds. Do not remove sdkconfig or change unrelated settings.

System initializes 80–160 MHz DFS and automatic light sleep. System additionally holds `usb_vbus` (a no-light-sleep lock) while the PMU reports valid USB power or an unknown power state. The hardware coordinator supplies existing cached PMU samples, including startup; a valid battery-only sample releases the lock. The startup log confirms configuration, not actual sleep entry. Keep the USB host connected during development. There is no artificial wake source, test task, current measurement requirement or separate PowerManagement service. Disconnected sleep/wake is verified with actual peripherals later; each driver must integrate its own natural wake source and any necessary PM locks.

## Persistent storage

Use `hardware::nvs` for small system/hardware settings and the MeshCore identity. Other MeshCore data uses the SD directory and batch policy in [MeshCoreStorage.md](MeshCoreStorage.md). Consumers own their namespaces and data formats; do not write raw structs with unstable layouts. Check all operation results, handle missing keys deliberately, commit successful mutations and close handles. Do not copy live handles or share them concurrently without caller synchronization. Avoid redundant flash writes and never perform NVS operations in ISR context or blocking EventBus callbacks. Never erase the partition automatically. See [NVS.md](NVS.md).

## Shared hardware buses

Include `Board.h` with `PRIV_REQUIRES board` for private driver use. Register I2C devices using `hardware::board::i2c_bus()` and their own addresses; use `hardware::board::spi_host()` for SPI2. Do not initialize the shared buses again. For compound SPI operations use `spi_lock()` before native bus acquisition, and release both on all paths. The gate is nonrecursive and task-context only. Driver-specific interrupt and sleep wake setup is deferred until the relevant hardware is integrated.

## Published event documentation

Every publishing component documents its events in its public header: fully qualified type and definition header, trigger, payload, context, retry/coalescing limitations. Do not duplicate event definitions. Components without publications need no event section. No ISR publishes EventBus events; ISR-safe Scheduler wake only, with non-IRAM GPIO service.

## Isolated manual hardware verification

Retain `hardware/hardware/HardwareVerification.cpp` in GitHub. `main/CMakeLists.txt` selects this standalone alternative `app_main` only with `MESHCORE_HARDWARE_VERIFICATION=ON` (default OFF); hardware and MeshCore production components contain no test hooks or fixture-only dependencies. Run tests through actual public APIs with bounded test-only deadlines. Write verification requires a disposable SD card and explicit `MESHCORE_VERIFY_STORAGE_WRITES=ON`. Use `MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=15` for rapid testing and reset to 1800 before the production build. CMake cache options persist until changed. See MeshCoreStorage.md for exact commands. Never use fixture RNG or keys for the real identity; never upload device data or generated secrets. No separate verification archive or permanent host-test framework.

## Optional peripheral lifecycle

Do not add optional peripheral init calls to the hardware coordinator. Consumers explicitly initialize and shut down their peripherals; declare their component dependencies in CMake. Drivers handle resource cleanup on error, keep unused hardware inactive and support reinitialization after successful shutdown. Assign one owner for runtime and lifecycle; named requests may share an optional device where agreed. The isolated opt-in verification may act as a consumer; retain the fixture but remove any test-only logic from production components before publishing.

## MeshCore upstream dependencies (D030)

Initialize the pinned Git submodules before native ESP-IDF configuration. Exact revisions and initial registration commands are in [MeshCorePort.md](MeshCorePort.md). Do not automatically download/update dependencies at build time. Preserve third-party source and licenses, keep compatibility adapters in MeshCorePort, and review each future upstream update explicitly. Do not log private identities or use deterministic verification seeds in production. Use isolated manual verification; remove any production test hooks before publication.

For the verified 4.1 baseline, upstream public MeshCore headers are marked SYSTEM PUBLIC in MeshCorePort CMake (Fix1). Keep the warning exception local to the port; never suppress application warnings globally. When publishing the pinned submodules, verify `git submodule status` and stage `.gitmodules` and both gitlinks. Do not re-add already registered submodules. See MeshCorePort.md for exact revisions and target evidence.

## MeshCore task and application interfaces (D031)

Keep all mutable protocol work in the MeshCore task. Submit bounded copied commands via public wrappers as real operations are introduced; no raw pointers to transient payloads or direct owner-state mutations. Accepted does not mean executed. Reserve default FreeRTOS notification slot for wake signals, queue before notifying, recheck source of truth and retain absolute deadlines. Use Main Scheduler only for Main; worker has its own wait. Keep production test opcodes and private test hooks absent. Dedicated verification is retained and excluded from ordinary builds. Public getters return synchronized bounded copies, not internal pointers; paged collection reads use revisions. Message events carry IDs; consumers retrieve independent message copies and recover from notification overflow via an agreed repository contract. Never expose private keys or call LVGL in the EventBus dispatcher. See MeshCoreTask.md and ARCHITECTURE.md.


## Stage 4.3 cleanup (historical, D032)

The production cleanup removes `hardware/hardware/HardwareVerification.cpp`, the weak owner hook, the one-shot test wake, fixture friend and forced-timeout helper, temporary SD checks, conditional CMake selection/definitions and test-only dependencies, and raw IRQ-byte diagnostics. Preserve dedicated GPIO47 reset configuration, bounded STDBY_RC/validated timeout recovery, useful terminal-error logs, ordinary airtime-derived TX, owner mailbox/notification/deadline behavior, raw RX drain/statistics, and System VBUS policy. No automatic radio/SD activation, test TX, simulated events or test polling at startup. The raw-stage drain deliberately discards frame contents after updating statistics; full protocol handling comes in 4.5.

## Cross-platform header names

The application coordinator public header is `meshcore/meshcore/include/MeshCoreApp.h`. Include it as `"MeshCoreApp.h"`. Do not retain the old `meshcore.h`, even as a forwarding header: Windows case-insensitive lookup can select it when upstream Dispatcher includes `<MeshCore.h>`, hiding upstream constants. Keep header basenames distinct ignoring case across application and upstream public include directories. When applying the 4.3 fix to an existing checkout, delete the obsolete lowercase header and reconfigure.


## USB reconnect regression (D033)

D033 target build succeeded but Windows still cannot re-enumerate USB after disconnected sleep. Retain automatic light sleep and VBUS guard, and keep `CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION=y`. Actual disconnected sleep/wake testing is assigned to revised 4.5 via BLE. USB enumeration remains a separate issue. Startup configuration logs alone do not prove sleep residency or wake cause.

## Mandatory pre-upload test cleanup

The user clarified D034 on 2026-11-30: remove temporary test logic and instrumentation from production components before upload; retain `HardwareVerification.cpp` and its optional build integration. Preserve permanent driver fixes and concise production errors. Document actual evidence and deferred tests. Obtain explicit authorization before committing, pushing, merging or publishing.

Historical 4.3 procedure (superseded by restored 4.4 fixture): the cleanup overlay required deleting `hardware/hardware/HardwareVerification.cpp`; also ensure the obsolete `meshcore/meshcore/include/meshcore.h` and `meshcore/meshcore/include/MeshCoreVerification.h` are absent (the first was renamed in Fix1; the second was retired in 4.2). Keep `MeshCoreApp.h` and pinned submodules. Run `idf.py fullclean`, `idf.py build`, then `idf.py flash monitor`. Verify foundation initialization, valid RTC/TimeService as applicable, startup barrier release and `MeshCore: Task ready (infrastructure only)`. Expect no `RADIO_TEST`, `MESH_TEST`, verification SD request, SX1262 automatic init or test TX. The radio remains off until an explicit valid configure/start command; this fixture-free boot is a startup regression, not another physical RF test. Record target results before publication.

Cleanup host regression: actual production driver, adapter, worker, application coordinator, System and hardware coordinator compiled with GCC C++17 `-Wall -Wextra -Werror` against temporary interface stubs. Driver simulation passed 12 terminal scenarios plus abort/CAD/restart/RX assertions. Adapter checks passed off/unconfigured startup, select, reset failure/retry, four restarts, invalid send, busy CAD rejection, unchanged airtime-derived timeout, successful TX, RX, abort, software-deadline accounting and stop. Actual worker/coordinator code under synchronous simulated scheduling passed radio-off startup, indefinite idle wait, mailbox configure/start, raw RX drain, restart and stop. VBUS guard passed USB, battery and invalid startup and ten repeated/transition samples per run. Symbol/source scans found no temporary owner verification path. These are host control-flow/interface checks only; no ESP-IDF target build or actual RTOS, RF, SD or sleep evidence for the cleanup build. No host files are included.

## Stage 4.4 identity and SD storage

Use the existing NVS partition and no partition-table changes. The device identity is committed once to `meshcore/identity`; all other persistent MeshCore data is on `/sdcard/meshCore/`. All settings/contact/channel changes are batched with the first dirty absolute deadline (1800 s default). The optional CMake cache override is `MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS`; it is a production configuration, not test instrumentation. Use an explicit normal build with `-D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800` before publication. See MeshCoreStorage.md. No temporary file/backup/checksum or automatic recovery; direct-write failures can damage the destination file. The SD and NVS data are not encrypted by this implementation.

### 4.4 final cleanup and startup gate

All three target fixture runs passed (31/31 + 7/7 + 5/5). The revised source already satisfies D034: no temporary production hooks found, so preserve the production files and `HardwareVerification.cpp` unchanged. The cleanup overlay updates documentation only. CMake cache flags from the 15-second test build must be reset explicitly:

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 build
idf.py flash monitor
```

Use a normal or blank SD card rather than the disposable test dataset. Do not erase NVS: keep the verified watch identity. On a blank card, normal startup SD loading and the later first batch are expected. Verify identity loaded, dataset loaded, SD released/powered down, radio off, startup barrier/worker ready, and no `STORAGE_TEST` output. This is a startup regression, not evidence that a 30-minute batch has elapsed. Record the actual production boot before publication. Keep the dedicated test fixture and opt-in build configuration tracked. No additional target results or GitHub publication claimed.


## Stage 4.5 BLE companion and PSRAM

Use published 4.4 baseline `18ea67f4`; see D036 and MeshCoreCompanion.md for current architecture and exact verification steps. New dependency pulls the already-existing hardware Bluetooth component into minimal builds. `sdkconfig.defaults` already contains the target-tested NimBLE settings; if existing sdkconfig has conflicting values, retain/enable the tested options from Bluetooth.md. Keep identity and SD format unchanged. Production automatically starts LoRa and BLE once dataset loaded. For actual battery sleep evidence, optionally enable `CONFIG_PM_PROFILING` during verification; no production test instrumentation. Use explicit `-D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800` for normal builds. Test-only PIN output exists only in isolated verification; do not share PINs. Keep fixture source tracked. Full actual protocol/messaging follows in 4.6. Target compile and app verification required before publication.

### 4.5 expanded companion verification

Extract corrected overlay; delete obsolete `main/CompanionPlatformBridge.cpp` and `.h` (new private Services equivalents included). Main CMake no longer builds them, and ordinary Main coordinates only five layers. Normal defaults remain verification OFF, storage fixture OFF, BLE restart fixture OFF, 1800 seconds. After `idf.py fullclean`, use `idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=15 build` on a disposable SD for fast app-driven persistence checks. `idf.py flash monitor`; do not erase NVS. A 15-second interval is not a production setting. For restart add `-D MESHCORE_VERIFY_BLE_RESTART=ON` in a separate verification run. For actual sleep evidence enable `CONFIG_PM_PROFILING` via `idf.py menuconfig`; existing sdkconfig values override defaults, and no production profiling flag is forced. Retain the optional verification file. Production: `idf.py fullclean; idf.py build` after returning profiling to normal configuration. Do not downgrade to older firmware after a v2 settings write without preserving/converting the settings data.

### 4.5 final cleanup and publication gate

Apply the consolidated cleanup overlay (includes the separately supplied Main/hardware CMake fix). Keep `HardwareVerification.cpp`; remove obsolete `main/CompanionPlatformBridge.cpp` and `.h` if present. No functional C++ edits since corrected target-tested source. If profiling was enabled solely for testing, disable `CONFIG_PM_PROFILING` in menuconfig; preserve tested NimBLE/PSRAM/DFS and modem sleep settings. Do not erase NVS or format SD. Restore clean production defaults:

```powershell
idf.py fullclean
idf.py build
idf.py flash monitor
```

Expect automatically active LoRa and BLE after valid identity and dataset load, no fixture logs/PIN or automatic fixture restart, normal SD batch interval 1800 s. Verify bonded app reconnect and settings/telemetry. The tested host results from earlier implementations remain historical evidence; final cleanup source-equivalence and build selection checks do not replace a real target build. Publish only after explicit user approval.
