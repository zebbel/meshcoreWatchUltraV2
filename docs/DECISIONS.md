# Architecture decision log

Status updated 2026-11-29. Agreed decisions are requirements for future milestones, not claims that code already exists. Update this log when a decision changes; record the reason and superseded decision.

| ID | Status | Decision | Rationale |
|---|---|---|---|
| D001 | Agreed | New repository `zebbel/meshcoreWatchUltraV2`, branch `main`; original repository is reference only. | Clean rebuild without breaking the existing firmware. |
| D002 | Agreed | Five layers: core, hardware, meshcore, services, watch_ui. | Clear responsibilities and independent background operation. |
| D003 | Agreed | Main calls only top-level init and loop functions. Each layer coordinates its internals. | Simple entry point; no peripheral or application logic in main. |
| D004 | Agreed | Hardware contains independent components for physical peripherals and central `hardware/hardware` coordinator. | Device ownership and consistent initialization. |
| D005 | Agreed | Rename Storage to NVS, including source, header, namespace and component references; keep SD separate. | Distinguish internal key/value storage from external files. |
| D006 | Agreed | Separate hardware communication from application policy; GPS scheduling belongs to services, UI inactivity to watch_ui. | Reusable drivers. |
| D007 | Agreed | One shared EventBus for every layer and component, with consistent typed publish/subscribe interfaces. | Decoupled notifications and no duplicated event mechanisms. |
| D008 | Agreed | Thread-safe asynchronous fan-out, fixed-size queues, explicit overflow handling, no runtime heap allocation in normal event processing. | Predictable memory and timing. |
| D009 | Agreed | Events describe occurrences; commands and state queries use public APIs. | Avoid unnecessary event-based RPC. |
| D010 | Agreed | Four application tasks: Main, MeshCore, GPS, WatchUI. EventBus dispatch and remaining services run in Main. | Only independent work receives its own task. |
| D011 | Agreed | No manual CPU affinity for application tasks; FreeRTOS chooses cores. | Flexible SMP scheduling. |
| D012 | Agreed | Single runtime owner for LVGL, GPS receiver and MeshCore state; synchronize shared buses and cross-task access. | Avoid races and conflicting device access. |
| D013 | Agreed | Init order Core → Hardware → MeshCore → Services → WatchUI. Startup barrier before dedicated tasks begin normal work. | Predictable dependency readiness. |
| D014 | Agreed | Critical startup failures stop normal operation; optional failures disable their feature only. | Safe degraded operation, including headless operation. |
| D015 | Agreed | EEZ Studio is visual design only; no Flow runtime or native Flow bridge. All UI behavior is handwritten C++. | Explicit state and control flow. |
| D016 | Agreed | Incremental design, implementation and testing, with documentation stored in repository. | Keep project manageable and decisions traceable. |
| D017 | Agreed | No automatic import of legacy architecture or unrelated patches. | New project starts clean. |
| D018 | Agreed | Pull current data through owner-provided thread-safe getters/snapshots; reserve EventBus for discrete occurrences requiring asynchronous notification. Refines D009. | Avoid unnecessary event traffic, duplicate state and subscriptions. |
| D019 | Agreed | Do not include automated test files, mocks, test scripts or test frameworks in the firmware repository or source deliveries. | Keep production firmware clean; verify builds and behavior on the watch. |
| D020 | Agreed | Enable automatic light sleep and 80–160 MHz DFS from System initialization; USB Serial/JTAG host connection prevents automatic sleep. Integrate natural wake sources and PM locks per peripheral. No artificial wake mechanism, power measurement requirements or separate power service yet. | Battery operation is a foundation requirement; preserve USB development access. |

## Open design questions

| ID | Resolve during | Question |
|---|---|---|
| O001 | Foundation | Exact CMake component discovery, baseline configuration, init/loop signatures and critical failure mechanism. |
| O002 | Core | Typed event representation, subscription handles, queue capacity, overflow policy, task handoff and bounded dispatcher work. |
| O003 | Core | Startup barrier implementation and readiness handshake; exact loop ordering and idle wait. |
| O004 | Hardware | Public interfaces, ownership and hardware init dependencies verified per driver; PMU/button event decoding; touch buffering. |
| O005 | MeshCore | Internal component layout, upstream version, companion integration, storage and thread-safe API/commands. |
| O006 | Services | Internal layout, GPS task API, acquisition policy, RTC/time/position synchronization. |
| O007 | Task integration | Task priorities, stacks, main task affinity configuration and wait/notification strategy. |
| O008 | Power | Wake sources, lock ownership, panel and radio sleep interactions, functional sleep/wake regressions. |
| O009 | UI | LVGL version/adapter, rendering lifecycle, screen controllers, input delivery, timeouts, brightness and pairing UI. |
| O010 | Hardware | NFC implementation is deferred; exact component naming beyond agreed NVS and layer names can be refined when integrated. |

## Clarifications

The later task-ownership decision supersedes the earlier illustrative hardware loop that called GPS processing from Main. GPS runtime processing belongs to its own task. The precise main-loop ordering was illustrative; init order is agreed. No CPU affinities or task priority numbers are agreed. Internal MeshCore, services and UI directories shown in ARCHITECTURE.md are planning placeholders until their individual designs are approved.

## Milestone 2.1 implementation choices (target startup verified; runtime delivery verification pending)

- Use one fixed-capacity typed FIFO with 64 entries and 32 subscription slots. Main dispatches at most 16 accepted events per pass. These are initial tuning values, not permanent resource requirements.
- Publish and stats are callable from tasks; subscription mutation and dispatch are Main-only. Callback-published events wait for a later pass. Subscription changes and recursive dispatch during callbacks are rejected.
- Queue-full publication returns false, preserves already accepted FIFO entries, increments rejection diagnostics. Critical producer-specific retry/resynchronization remains mandatory when those drivers are implemented. No ISR publication API yet.
- Use grouped event payload headers and a central std::variant registration. No large or borrowed payloads; the initial event set is provisional pending component milestones.
- The original temporary one-tick wait is superseded by step 2.3. Startup barrier source is prepared in step 2.2. See EVENTBUS.md for the concrete API and verification notes.

## Event policy refinement

The user removed `BatteryChanged` from its definition and variant entry; both removals verified in GitHub. GPS fix events and touch movement remain subject to actual consumer requirements.

## Milestone 2.2 implementation choices

- Static FreeRTOS EventGroup with one persistent ready bit; no extra task. Main initializes and releases it; future worker tasks wait without clearing the bit.
- Release on first Core loop; preserve main.cpp. Other layer loops must skip normal work until readiness if they are no longer empty. Critical initialization failure must prevent normal return to Main.
- `SystemReady` is a best-effort informational event after release; the persistent bit is the synchronization authority.
- Worker-specific initialization handshakes remain open; Main waiting is introduced in step 2.3. Target verification of this source is pending.

## Milestone 2.3 implementation choices (target verification pending)

- Static binary semaphore in Scheduler, initialized before EventBus. No extra task, task-notification index or dynamic allocation.
- Successful EventBus publication wakes Main after unlocking the queue. Wake requests coalesce; event payloads remain in the FIFO.
- Main waits for an explicit signal or the earliest component deadline; no fixed polling fallback. If no work or deadline exists, wait indefinitely. Pending events or already due deadlines use a one-tick fairness delay. This supersedes the provisional 50 ms design.
- Preserve Main ordering and Startup behavior; future nonempty layer loops must guard readiness. No ISR wake API until actual IRQ integration. Main-owned components retain absolute monotonic deadlines and resubmit each pass; Scheduler computes their minimum and consumes it at wait. Owner-task mailboxes, precise device timing and power policy remain open.
- User moved EventBus initialization failure handling and logging into EventBus (`void init()`); the coordinator no longer reports periodic overflow diagnostics. Retain statistics and explicit publication failure.

## Milestone 3.2 implementation choices (target verification pending)

- Use the reference Storage adapter API under `hardware::nvs`, with `void init()` and component-local critical failure handling. No automatic erase of NVS on initialization failure; preserve persistent data.
- Existing partition layout and sdkconfig remain unchanged. Caller owns each handle and explicitly commits changes. Reject opening into a live handle. No implicit application settings or storage migrations.
- NVS adds no task, loop, timer, EventBus events or permanent power lock. System configuration is unchanged.

## Milestone 3.3 implementation choices

- Board uses the original firmware wiring, I2C0 and SPI2 with DMA and a 4096-byte transfer limit. Pin names use snake_case. I2C addresses belong to drivers.
- Retain the proven shared SPI gate for compound SD and manual CS operations, using a static nonrecursive mutex. ESP-IDF handles individual bus transactions. Drivers must acquire the shared gate before native SPI bus locks and release in reverse order.
- Board installs the shared GPIO ISR service once with flags 0 (non-IRAM), superseding the earlier deferred installation decision. Peripheral drivers own their individual handlers and wake sources; they never install or uninstall the shared service. No synthetic wake or polling.
- User selected a single factory partition without OTA; 64 KiB NVS and 128 KiB coredump. PSRAM 8 MiB quad at 80 MHz verified by boot log.

## Milestone 3.4 implementation choices

- One complete AXP2101 delivery, not separate driver-function milestones. Preserve original rail voltages and charger settings; initial peripheral rails off. Retain the LilyGO gauge model and version marker.
- Public headers document published event types and delivery semantics. Raw short-key event is distinct from physical button edges.
- Provisional measurement intervals 60 s battery / 10 s VBUS, 100 ms error/event retry. Main owns IRQ processing, static mutex serializes PMU transactions, GPIO7 low-level sleep wake, ISR-safe Scheduler signal. Target startup, battery readings, deadlines and POWER event verified; charger transitions, rail switching and disconnected sleep pending.

## D021 — Headless MeshCore first (agreed 2026-11-28)

Prioritize SX1262 → SD → PCF85063A → Bluetooth → MeshCore after the verified foundation and XL9555. Defer Buttons, GPS, motion, haptics, touchscreen, display, NFC and audio until headless MeshCore is operational. This changes development priority, not layer/task ownership or the eventual architecture. Exact interfaces and final startup dependencies remain open.

## Temporary hardware verification exception to D019

Agreed: every new hardware component has an optional manual verification source, separate from production logic but included in the same component ZIP for actual watch hardware. One guarded coordinator call, conditional build inclusion, no test framework or permanent test source. Delete the file and reconfigure before committing production firmware. D019 continues to prohibit permanent automated test infrastructure.

## Milestone 3.5 implementation choices

- XL9555 exposes only named board functions, not generic pin access or register snapshots. Haptic and display enable are LOW at startup, SD detect is input; other pins unchanged.
- Static mutex protects compound register operations; readback verifies changed bits. No production loop, events, deadlines or sleep wake source. SD detect compensates for polarity inversion.
- Temporary verification reads SD detect every two seconds using Scheduler; no output toggling or separate VERIFICATION.md. Target startup and SD presence/removal verified; reinsertion, runtime output switching and concurrent access pending.

## Agreed — Consumer-owned hardware lifecycle

- Central hardware startup is restricted to System, NVS, board, AXP2101 and XL9555. All subsequent optional devices are initialized only by their consumer.
- Drivers own resource acquisition, power, interrupts, wake sources, rollback and shutdown; consumers own the timing and handle failures. One lifecycle owner for shared devices; no generic resource manager yet. SD is a specific exception to single-consumer ownership, refined by D022 below.
- SX1262 initialization and runtime are owned by MeshCore; temporary verification substitutes Main. No LoRa forwarding wrapper, additional task or raw radio EventBus events. Preserve the reference SPI/oscillator settings, with bounded synchronous CAD and asynchronous TX.
- Implementation choice: init binds the calling task and optionally accepts an ISR-safe wake callback instead of a separate set_wakeup_task API. CAD thresholds are provisional, not validated across profiles.

## D022 — Shared SD lifecycle and named consumer ownership (agreed 2026-11-29)

- SD is an independent generic hardware component, not a MeshCore-specific service. Explicit `request(consumer)` and `release(consumer)` control lifetime. First successful request powers on and mounts the card; last release unmounts and powers it off. Multiple independent consumers can hold requests concurrently. This refines the earlier single-lifecycle-owner decision for SD only.
- Track each consumer by a unique name, not merely an anonymous reference count. Duplicate requests and unmatched releases are errors and must not change ownership. Consumers explicitly balance successful requests and releases. Derive the active count from the registry.
- Filesystem access is separate from lifetime ownership. A consumer-specific scoped Session verifies an outstanding request and serializes access; it does not implicitly request or release the device. Consumers use standard ESP-IDF VFS/POSIX operations and close all file/directory handles before leaving the session.
- The SD driver owns physical card access, synchronization, mount state, power and hardware error handling. Consumers own file formats, integrity, checksums, backups, recovery and identity validation. No automatic formatting or automatic remount.
- Prioritize technical reliability over speculative battery optimization. Long-lived requests keep the card mounted and powered, but must not permanently block automatic light sleep. No automatic inactivity timer, SD task or production polling. Optimize access patterns later if necessary, without changing the ownership interface.

## Milestone 3.7 implementation choices and verification

- `hardware/SD`, namespace `hardware::sd`; ALDO1, XL9555 card detection, existing SPI2, GPIO21, FAT at `/sdcard`. Initial SD clock 10 MHz, eight open files, 16 registry slots with case-sensitive names up to 31 bytes. These limits are implementation defaults.
- Static recursive SD mutex; same-task/same-consumer nested sessions supported; cross-consumer nesting, unregistered access and lifecycle calls inside an active session rejected. Default mutex/gate wait 10 seconds, not a maximum file I/O duration. Registry and lifecycle changes serialized.
- Preserve Board SPI gate across outermost sessions and mount/unmount. Temporary no-light-sleep lock during bus ownership only; lock order SD mutex → PM lock → Board gate → SDK bus lock. Keep sessions short. Transaction-level arbitration deferred pending validation; radio SPI timing unchanged at 1 MHz with 2 us CS setup/hold.
- Failed request grants no ownership. Observed card removal invalidates access and further requests until all consumers release. No polling-based hotplug detection; removal between probes may go unnoticed. I2C probe failure is distinguished from confirmed removal. Cleanup and release remain possible after removal. Successful cleanup allows a new explicit request. Failed unmount/power-off latches a terminal fault; no unsafe retry of uncertain SDK resources. See SD.md for detailed error semantics.
- No SD EventBus events or unconditional initialization; future consumers declare their own component dependency. Temporary verification runs in Main, not separate application tasks.
- Target build initially failed on signed-to-unsigned narrowing in CardInfo initialization; explicit casts corrected it. User boot logs from 2026-11-29 (ESP-IDF 6.1.1, app 7d9bff4-dirty, compiled 10:41:21) verify successful build, ownership safeguards, nested sessions, file operations, last release, repeated mounting, persistent access, removal cleanup and graceful boot without card. Card capacity 31,914,983,424 bytes; 512-byte sectors. Basic radio coexistence and cleaned-radio receive regression passed; no radio errors reported in supplied logs.
- Initial hardware verification is sufficient to proceed to RTC. Runtime reinsertion with explicit request, cross-task concurrency, sustained SD writes with radio traffic and disconnected light-sleep/wake remain deferred functional checks. Temporary verification must be removed and reconfigured before production commit. GitHub publication by user only.

## Source delivery convention (agreed 2026-11-29)

Use the current V2 GitHub source as the authoritative baseline. Deliver only new/modified source, build configuration and project documentation in a ZIP preserving repository paths. No INTEGRATION.txt or separate implementation-instruction file; integration instructions belong in chat. The user integrates, compiles, tests and publishes. No assistant GitHub writes without explicit authorization.

## D023 — RTC and time synchronization (agreed 2026-11-29)

- PCF85063A is the primary local time reference; ESP-IDF native UTC wall clock serves runtime consumers. TimeService owns RTC lifecycle and synchronization policy. No duplicate software-clock anchor, timezone policy or application logic in the RTC driver.
- RTC driver is non-destructive on initialization, uses shared I2C0 at address 0x51, and exposes thread-safe init/shutdown, availability, status and UTC read/write. Shutdown unregisters the I2C device without stopping the oscillator. No request registry, extra task, production polling, alarm, timer, IRQ, EventBus event or permanent PM lock. Calendar years 2000–2099, uint32_t Unix seconds; application plausibility belongs to TimeService.
- Restore native wall clock from valid RTC on startup. Periodically compare RTC and system UTC and correct system time from RTC, never the reverse during ordinary operation. Initial proposed interval 15 minutes, correction threshold absolute difference greater than two seconds; refine after functional sleep/drift verification. Schedule in Main via Scheduler, without another task; opportunistic checks may be considered later.
- Valid GNSS time and MeshCore companion SET_DEVICE_TIME are external synchronization sources. TimeService validates and updates both clocks; do not assume every phone connection sends time. Continue valid system UTC on RTC error; do not treat invalid RTC as trusted time. Keep monotonic Scheduler/timeout time independent of UTC. Review MeshCore unique timestamps for backward corrections.
- Milestone 3.8 implements hardware only. TimeService synchronization, validity tracking, external source policy and MeshCore command handling are deferred to integration; minimal TimeService must be ready before headless MeshCore needs UTC. Current startup layer order remains unchanged; resolve dependency/worker readiness at integration.
- RTC read uses one seven-register calendar burst; invalid BCD, impossible dates, STOP and OS flags rejected. Writes stop calendar, select 24-hour mode, write and restart, verify readback. A potentially partial write invalidates subsequent reads in the current boot until a verified write; this software latch is not persistent across reboot. Preserve calibration and unrelated controls. Static mutex serializes operations; I2C errors propagate.

## D024 — Scope temporary hardware verification (agreed 2026-11-29)

- Replace previous temporary hardware checks when implementing a new peripheral. Retain earlier checks only when the new peripheral requires them or a meaningful cross-component interaction must be verified (for example SD and SX1262 sharing SPI2).
- Keep verification-only includes and CMake dependencies limited to the selected checks. Preserve earlier verification results in documentation, not in accumulating test code. RTC verification is RTC-only; SD and SX1262 checks are removed. Foundation initialization and normal production behavior remain unchanged. The D019 temporary verification exception and removal-before-production rule still apply.

## Milestone 3.8 verification and deferral (agreed 2026-11-29)

- User serial log, 2026-11-29: ESP-IDF 6.1.1, app `1fd883c-dirty`, compiled 11:22:52. Target build and boot passed; RTC accessible at 0x51, OS=0, STOP=0, valid calendar. Invalid timestamp rejected; existing time preserved (write test disabled). Shutdown/reinit passed. UTC advanced from 1795947791 to 1795947811 over 20.040 seconds of logged elapsed time, with four successful five-second progression checks. This demonstrates short-term progression, not clock accuracy or disconnected sleep behavior.
- User decided to defer RTC write/readback and calendar rollover verification until another time source is integrated (companion or GNSS). Preserve the existing valid calendar; no artificial timestamp write is required for this milestone. Restart retention and disconnected sleep remain unverified. Initial read-only verification is sufficient to proceed to Bluetooth (3.9). TimeService policy in D023 remains unchanged.
