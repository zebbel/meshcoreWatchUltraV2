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

At each milestone, test the new functionality and prior completed behavior. Do not include permanent automated test files, test directories, mock hardware or FreeRTOS implementations, test scripts or test frameworks. Retain the single current optional manual hardware verification source and its guarded build integration under D027; exclude it from a production checkout/build by removing or moving the source locally (retain it in GitHub). Do not embed simulated test events in production code. Internal checks outside the delivered source are permitted. Verify ESP-IDF compilation, serial startup and real device behavior on the watch. A build passing is not evidence that radio, BLE, sleep or display behavior works on hardware. Record optional component failure tests, task/queue behavior, and functional sleep/wake behavior as those features become available. Preserve existing reference behavior where relevant, but do not assume the reference firmware is itself regression-free.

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

System initializes 80–160 MHz DFS and automatic light sleep. The startup log confirms configuration, not actual sleep entry. Keep the USB host connected during development. There is no artificial wake source, test task, current measurement requirement or separate PowerManagement service. Disconnected sleep/wake is verified with actual peripherals later; each driver must integrate its own natural wake source and any necessary PM locks.

## Persistent storage

Use `hardware::nvs` for small persistent settings. Consumers own their namespaces and data formats; do not write raw structs with unstable layouts. Check all operation results, handle missing keys deliberately, commit successful mutations and close handles. Do not copy live handles or share them concurrently without caller synchronization. Avoid redundant flash writes and never perform NVS operations in ISR context or blocking EventBus callbacks. Never erase the partition automatically. See [NVS.md](NVS.md).

## Shared hardware buses

Include `Board.h` with `PRIV_REQUIRES board` for private driver use. Register I2C devices using `hardware::board::i2c_bus()` and their own addresses; use `hardware::board::spi_host()` for SPI2. Do not initialize the shared buses again. For compound SPI operations use `spi_lock()` before native bus acquisition, and release both on all paths. The gate is nonrecursive and task-context only. Driver-specific interrupt and sleep wake setup is deferred until the relevant hardware is integrated.

## Published event documentation

Every publishing component documents its events in its public header: fully qualified type and definition header, trigger, payload, context, retry/coalescing limitations. Do not duplicate event definitions. Components without publications need no event section. No ISR publishes EventBus events; ISR-safe Scheduler wake only, with non-IRAM GPIO service.

## Manual hardware verification (D024, D027)

Each new hardware component is delivered in one ZIP containing complete source, integration files, updated documentation and the optional `hardware/hardware/HardwareVerification.cpp` using public APIs and real EventBus subscriptions where relevant. The temporary 4.2 owner-task fixture was removed after target verification; do not retain test-specific worker hooks or source-content CMake detection. The coordinator invokes `hardware::verification::loop()` at one guarded location after normal hardware processing. Retain the current file and its CMake integration in the repository after cleanup; replace the test when the next hardware component is delivered, unless a meaningful cross-component interaction requires keeping part of it. Do not accumulate tests. The production driver must not contain test-only commands, simulated events or test-specific logic. The source is automatically built and executed when present; no configure flag. Component dependencies must be available during ESP-IDF's early component discovery; gate the verification translation unit and coordinator compile definition, not the dependency discovery itself.

With the file present, run `idf.py reconfigure` and `idf.py build flash monitor`. To exclude verification from a production build, temporarily move the file outside the component, then reconfigure and build. Keep the current source tracked in GitHub. The old HARDWARE_VERIFICATION cache option is ignored. Do not provide a second verification archive. No extra test tasks, simulated events, blocking delays or permanent polling. For periodic output use a temporary Scheduler deadline or real worker wake; read cached snapshots without forcing measurements. Observe events in Main, check subscription failures and distinguish invalid readings from valid zero values. Do not change power rails or persistent settings without an explicitly agreed safe procedure. Record actual observed results in ROADMAP.md, not the manual source. Later hardware deliveries replace this single file with the relevant component verification. Components with no meaningful runtime data may use startup logs and safe status checks.

Do not create a separate VERIFICATION.md. Keep component-specific manual verification instructions in comments in HardwareVerification.cpp. Do not expose private driver APIs merely for verification.

## Optional peripheral lifecycle

Do not add optional peripheral init calls to the hardware coordinator. Consumers explicitly initialize and shut down their peripherals; declare their component dependencies in CMake. Drivers handle resource cleanup on error, keep unused hardware inactive and support reinitialization after successful shutdown. Assign one owner for runtime and lifecycle; named requests may share an optional device where agreed. The optional HardwareVerification.cpp may act as that consumer. Retain the manual source and guarded integration; exclude verification from production builds by making the source absent locally under D027. No separate VERIFICATION.md.

## MeshCore upstream dependencies (D030)

Initialize the pinned Git submodules before native ESP-IDF configuration. Exact revisions and initial registration commands are in [MeshCorePort.md](MeshCorePort.md). Do not automatically download/update dependencies at build time. Preserve third-party source and licenses, keep compatibility adapters in MeshCorePort, and review each future upstream update explicitly. Do not log private identities or use deterministic verification seeds in production. Keep one manual verification source, replacing the previous test as milestones progress.

For the verified 4.1 baseline, upstream public MeshCore headers are marked SYSTEM PUBLIC in MeshCorePort CMake (Fix1). Keep the warning exception local to the port; never suppress application warnings globally. When publishing the pinned submodules, verify `git submodule status` and stage `.gitmodules` and both gitlinks. Do not re-add already registered submodules. See MeshCorePort.md for exact revisions and target evidence.

## MeshCore task and application interfaces (D031)

Keep all mutable protocol work in the MeshCore task. Submit bounded copied commands via public wrappers as real operations are introduced; no raw pointers to transient payloads or direct owner-state mutations. Accepted does not mean executed. Reserve default FreeRTOS notification slot for wake signals, queue before notifying, recheck source of truth and retain absolute deadlines. Use Main Scheduler only for Main; worker has its own wait. Keep production test opcodes absent and use the single current source-presence verification file with public APIs; do not retain private test hooks in production. Public getters return synchronized bounded copies, not internal pointers; paged collection reads use revisions. Message events carry IDs; consumers retrieve independent message copies and recover from notification overflow via an agreed repository contract. Never expose private keys or call LVGL in the EventBus dispatcher. See MeshCoreTask.md and ARCHITECTURE.md.
