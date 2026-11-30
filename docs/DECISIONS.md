# Architecture decision log

Status updated 2026-11-30. Agreed decisions are requirements for future milestones, not claims that code already exists. Update this log when a decision changes; record the reason and superseded decision.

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
| D020 | Agreed | Enable automatic light sleep and 80–160 MHz DFS from System initialization; USB Serial/JTAG host connection protection plus System VBUS guard (D033). Integrate natural wake sources and PM locks per peripheral. No artificial wake mechanism, power measurement requirements or separate power service yet. | Battery operation is a foundation requirement; preserve USB development access. |
| D033 | Agreed; target pending | System holds a no-light-sleep lock while valid PMU charger/VBUS power is present or power state is unknown; releases on valid battery-only sample. Retain SDK USB protection and DFS. | USB reconnection failed with automatic sleep enabled; disabling sleep restored access. |
| D027 | Agreed | Keep the latest manual hardware verification and guarded build integration tracked; disable verification for production. | User can publish current hardware tests without shipping test execution. |
| D028 | Agreed (requirements); target verification pending | UBX GPS, on demand, named consumers; service owns time/position acquisition policy. | Minimize idle power and avoid coupling GNSS to applications. |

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

Agreed: every new hardware component has an optional manual verification source, separate from production logic but included in the same component ZIP for actual watch hardware. One guarded coordinator call, conditional build inclusion, no test framework. D027 supersedes the earlier requirement to delete the manual verification before commit: retain the latest verification and its guarded CMake integration, automatically included when present (D027 revision). D019 continues to prohibit permanent automated test infrastructure.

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
- Keep verification-only includes and CMake dependencies limited to the selected checks. Preserve earlier verification results in documentation, not in accumulating test code. RTC verification is RTC-only; SD and SX1262 checks are removed. Foundation initialization and normal production behavior remain unchanged. The D019 manual verification exception applies; D027 supersedes the earlier removal-before-commit rule.

## Milestone 3.8 verification and deferral (agreed 2026-11-29)

- User serial log, 2026-11-29: ESP-IDF 6.1.1, app `1fd883c-dirty`, compiled 11:22:52. Target build and boot passed; RTC accessible at 0x51, OS=0, STOP=0, valid calendar. Invalid timestamp rejected; existing time preserved (write test disabled). Shutdown/reinit passed. UTC advanced from 1795947791 to 1795947811 over 20.040 seconds of logged elapsed time, with four successful five-second progression checks. This demonstrates short-term progression, not clock accuracy or disconnected sleep behavior.
- User decided to defer RTC write/readback and calendar rollover verification until another time source is integrated (companion or GNSS). Preserve the existing valid calendar; no artificial timestamp write is required for this milestone. Restart retention and disconnected sleep remain unverified. Initial read-only verification is sufficient to proceed to Bluetooth (3.9). TimeService policy in D023 remains unchanged.


## D025 — Shared Bluetooth lifecycle and independent consumer transports (agreed 2026-11-29)

- Use one NimBLE BLE peripheral/GATT server and one physical smartphone connection. Multiple named consumers own independent binary transport services, UUIDs, bounded static RX/TX queues and wake callbacks. The first request starts Bluetooth and advertising; the last release stops the host and controller. Releasing one consumer must not disconnect others. Duplicate requests and unmatched releases are rejected. No MeshCore-specific protocol or UUIDs in the production hardware component.
- Register service definitions before first request, while off. No live GATT database changes. Registered inactive services reject application data; all registered services are discoverable after connecting. Initially two transport slots (12 RX and 12 TX frames each, 258 bytes per frame), one write-with-response per RX frame and one notification per TX frame; no extra framing. Preferred ATT MTU 517, enforce negotiated payload limit. More specialized service types and multiple physical connections deferred.
- Accept new pairing whenever Bluetooth is enabled; no separate pairing mode. Authenticated encrypted bonding with MITM/passkey, LE Secure Connections enabled, persistent SDK bond storage and stable public identity preferred. Fixed or random six-digit PIN; shared configuration is supplied by caller, active PIN accessible via status, no production credential logging. Repeat pairing replaces only the stale peer bond, not all bonds. Application-owned pairing PIN persistence may be added with settings; SDK bond persistence is distinct.
- Use NimBLE host task and direct per-consumer wake callbacks, static application queues, round-robin host event TX, bounded retry for transient congestion and explicit failure counters. No extra application task or polling. Do not route binary frames through EventBus; initial status notifications use wake callbacks and getters. Global EventBus connection/pairing events deferred until actual consumers require them (D018). Disconnect/release clears pending transport frames; session generation distinguishes physical links. Send success means queued, not delivered; notifications have no application acknowledgement.
- Keep existing System DFS/automatic light sleep; use compatible SDK BLE controller power configuration and validate disconnected operation on target. No unconditional application PM lock. Controller modem sleep/low-power clock choices require SDK/board confirmation; no claim that automatic sleep works with BLE enabled yet.
- Initial verification uses two independent echo services, not previous RTC/SD/radio checks (D024). The temporary serial PIN is verification-only. Verify isolation, pairing, bonding, MTU, queue behavior, last release and reinitialization. No firmware publication authorized.

## D026 — GPS and TimeService before MeshCore (agreed 2026-11-29)

Refines D021: Bluetooth (3.9) → GPS (3.10) → TimeService (3.11) → MeshCore (4). GPS exposes validated UTC and position through its own component/task; it never sets either wall clock. TimeService consumes GNSS UTC, restores RTC at startup, corrects system UTC periodically per D023 and writes both clocks from valid external time. Verify RTC writes with real GNSS UTC, not an artificial calendar. GPS reception/power is optional for normal MeshCore operation. Smartphone time command is integrated during MeshCore. Remaining watch peripherals still deferred until headless operation.

## Milestone 3.9 lifecycle correction (2026-11-29)

- Initial target build passed after correcting misleading indentation in the authentication case. User logs show fast/slow advertising, authenticated pairing, ATT MTU 517, separate A/B notification submissions and successful B release/reactivation without changing connection generation. Bonded reconnection following an unintended MCU reboot was observed.
- Runtime RESTART exposed a reproducible controller fault: last release reported success at 703.315 s; restart at 708.325 s; InstrFetchProhibited (PC=0) in r_llm_hci_command_handler at 708.345 s, followed by ESP32 reboot. Root cause not established; initial heap 308,439 B, active 240,331 B, stopped 308,203 B.
- Correction under D025: quiesce in host context, destroy retry timer before stopping host, remove pending TX work, stop active advertising and confirm GAP disconnect, then stop host, wait for task parking/deletion and deinit from lifecycle owner. Check controller IDLE before/after; uncertain cleanup remains terminal fault. Retain checked manual task creation for error handling. No API/security changes or reboot workaround. Target validation pending.
- BLE_INIT explicitly reports that light sleep cannot apply while Bluetooth is enabled using main XTAL. Preserve current clock settings while isolating the restart fault. Compatible BLE controller clock/modem sleep remains unresolved.

### D025 implementation follow-up — Fix3

Fix2 restart still intermittently crashed in HCI event allocation; runtime pool allocation exposed an outstanding-block assertion during shutdown. Explicitly deinitialize both application-owned NPL events after the host exits and before SDK deinit, including startup rollback. Preserve all D025 requirements and retain runtime pool allocation for diagnostics only until target validation. Do not suppress the SDK assertion. Remaining SDK-internal event ownership and exact crash cause are unconfirmed.

### D025 implementation follow-up — modem sleep candidate

Fix3 completed two runtime restart/reconnect cycles with identical heap readings and no panic. Preserve explicit NPL cleanup and runtime memory allocation. Select SDK modem sleep mode 1 and main XTAL retained during light sleep, without changing RTC clock, USB protection or System PM policy. External 32 kHz clock wiring is unverified and internal RC is unsuitable for connected BLE. This is a candidate configuration pending target validation, not a confirmed power saving. Temporary PM_STATUS queries PM configuration and lock counts only, without modifying policy or adding periodic activity.


### D025 implementation follow-up — target results and production cleanup (2026-11-29)

This supersedes earlier pending initial-build and candidate-configuration statements for Bluetooth. Fix3 on ESP-IDF 6.1.1 completed two shutdown/restart/reconnect cycles without panic or MCU reboot; stopped/restarted heap identical across both cycles (307603/263991 B). Explicit NPL event cleanup and runtime memory-pool allocation are retained in production. Three A notifications submitted after cycle 2; no failures reported. This does not establish long-term leak freedom or maximum-frame behavior.

The modem sleep configuration was then built and tested: main XTAL retained in light sleep, prior warning absent, both consumer echo submissions successful. USB-connected diagnostics showed the USB Serial/JTAG no-sleep lock; user reported `LS=1 lock=0` on battery. This confirms sleep eligibility only. Physical current measurement is unavailable to the user and is not a milestone requirement. Actual sleep residency and remaining power/lifecycle/transport stress checks stay open for integration; see ROADMAP and Bluetooth.md.

At the user's request, prepare production cleanup for their GitHub update: remove successful-shutdown diagnostic traces from the two drivers while retaining functional cleanup, checked controller state, errors and ownership messages; exclude temporary hardware verification from the production CMake file. User must delete the temporary verification source from checkout. No test services, test commands, serial PIN output, or PM diagnostic command in production. Keep dormant coordinator guard for future manual verification under D024. No changes to public API, pairing policy, transport, scheduler, System PM, or other hardware. Cleanup target build and smoke test remain pending; no commit or publication performed. D026 order unchanged: GPS, TimeService, MeshCore.


## D027 — Retain current manual hardware verification (historical; superseded 2026-11-30)

Supersedes earlier deletion-before-commit requirements in D019's manual verification exception, D024, ROADMAP and the development guide. Keep `hardware/hardware/HardwareVerification.cpp` and its guarded CMake integration in the repository, including cleanup deliveries. Only one current manual peripheral verification is retained; replace it when implementing the next hardware component unless meaningful cross-hardware testing is required. Remove test-only code from production drivers, not functional cleanup logic. No automated test files/frameworks or simulated hardware in production. Build and execute automatically whenever HardwareVerification.cpp exists; no configure flag. For a build without verification, move the source outside the component locally and reconfigure; retain it in GitHub. Component requirements needed for verification are declared unconditionally for ESP-IDF early dependency discovery; only the verification translation unit and coordinator macro are gated. No test task or unconditional optional peripheral initialization. User confirmed the Bluetooth GitHub update; main tree `2c3f444664d6fe37cdb364b3d2070e2a25f64b6e` contains Bluetooth and the retained previous verification. No target cleanup build is inferred from this update.

## D028 — On-demand GNSS hardware (agreed 2026-11-29)

- Native u-blox UBX binary protocol; GPS defaults off. Named consumer ownership. TimeService requests a time observation periodically/on demand and releases on acceptable UTC or its own deadline. Ordinary RTC comparison does not require GNSS. MeshCore does not require continuous GPS; it may request position as needed. A future tracking/navigation component keeps its own request active while tracking. Driver does not schedule acquisitions or own consumer policy. Specific TimeService intervals, thresholds and retries remain undecided.
- GPS hardware component owns MIA-M10Q UART, configuration and navigation snapshots; one event-driven GPS task only while needed. Use existing Board GPIO43 TX / GPIO44 RX / GPIO13 PPS and AXP2101 GPS rail. Preserve backup supply. Volatile CFG-VALSET, NAV-PVT 1 Hz, NMEA output disabled; no persistent writes/reset. UART1 at 38400 8N1, main crystal clock. Bounded ACK retry and transport liveness deadline are hardware error handling, not acquisition policy.
- Implementation choices pending user review: pin worker to core 1 to allocate/free its UART ISR on the same core (narrow proposed exception to D011, not a general affinity change). Hold a named NO_LIGHT_SLEEP lock only while the GNSS UART/power is active to avoid losing UBX characters across sleep; release on final cleanup. This limits light sleep during continuous tracking; PPS-based wake and lower-power GNSS modes are deferred. No changes to System DFS, BLE or RTC configuration.
- Position and UTC independently validated, with native integer units and monotonic sample timestamps. Retain last valid data in RAM, clear current validity on invalid samples, stream timeout, stop and new session. UTC date/time validity and quality indicators exposed; TimeService decides acceptable time and alone updates RTC/system UTC. No PPS or precision timing claim. No new EventBus type yet: worker wakes Main through Scheduler on state/PVT changes, consumers pull snapshots, following the data-pull policy in ARCHITECTURE.md. Discrete notifications can be added for actual consumers during integration.
- First request accepts ownership asynchronously, not a fix. Worker startup/stream fault reports status and attempts cleanup; consumers release ownership. Last release signals stop and joins with bounded wait; retain final ownership on cleanup failure so it can be retried. No unsafe restart/reboot workaround. Normal operations do not log positions or raw time; optional manual verification prints them.
- Source and documentation prepared; host parser checks passed. ESP-IDF build, receiver configuration, physical position/UTC, power and task cleanup, reinitialization and coexistence checks remain pending. D026 sequence unchanged; GPS then TimeService then MeshCore. See MIA_M10Q.md. No GitHub writes authorized or performed.

## D027 revision / GPS offline verification (2026-11-29)

User requires source-presence-based verification inclusion, not an opt-in flag. GPS acquisition must be testable on battery without USB. Keep production GPS unchanged. Verification uses a 900 s initial budget, 60 s restart budget, existing NVS public API and a single versioned report blob in the verification namespace. Checkpoint milestones and periodic progress; replay completed or interrupted report after reset and every 30 s for late USB attachment. Do not rerun automatically for a saved matching run ID; change the run ID explicitly to repeat. The report contains actual position/time data, and no clocks are set. These are verification-only behaviors. Target validation pending.

## D028 follow-up — GPS cleanup and deferred verification (2026-11-29)

Initial ESP-IDF 6.1.1 target build and foundation startup passed on 2c3f444-dirty. Default PMU rail off, invalid/duplicate/unmatched ownership handling, two concurrent logical owners, UART1 at 38400, CFG-VALSET ACK and 40 NAV-PVT frames with zero reported errors verified. Active GPS sleep guard observed; internal heap 352471 B before and 347043 B active (5428 B delta). No valid position or UTC observed. Offline variant subsequently built and recovered an INTERRUPTED run 1 NVS checkpoint ending after the second request; reset cause unknown. This confirms checkpoint recovery, not completed offline acquisition. User explicitly deferred further GPS tests and requested cleanup for GitHub. Remove successful setup log traces, retain fault and ownership logs and functional driver code; retain current offline verification and source-presence CMake under D027. No automatic interrupted-run restart or run-ID change in this cleanup; deliberately increment report_run_id to repeat later. Valid time/position, last-release cleanup, restart, completed report persistence and coexistence remain unverified. No target cleanup build or GitHub publication claimed. Next planned discussion is TimeService (3.11), with GNSS-based RTC write validation still open.

### Milestone 3.10 component naming

At the user’s request, rename the GPS hardware component, public header, implementation and component documentation to MIA_M10Q, matching the receiver chip naming convention. Retain `hardware::gps`, the UBX parser, task name, PM lock name, NVS verification key and run ID. Update CMake and includes. No functional changes; renamed target build remains pending. Offline acquisition and cleanup tests remain deferred.

## D029 — TimeService policy (agreed 2026-11-29)

Refine D023/D026: Main-owned TimeService, native system UTC, PCF85063A restore and 15-minute comparison with >2 s correction. No persistent synchronization history. GPS every 23 hours after success (or valid RTC boot), immediately after startup if time invalid, one-hour retry after failure. Start 60 s, double with cap 300 s for valid clock and 900 s otherwise. Fresh resolved UTC independent of fix; confirmation when available and tAcc <=100 ms. Opportunistic GPS once per receiver generation, authorized smartphone time accepted; reset interval and timeout after external success. No extra task, timers or timezone policy. RTC write failure prevents stale RTC restoration until repaired. Queue phone/manual sync commands for Main. Verification always requests GPS at boot and retains offline NVS checkpoints and last completed report; source-presence CMake policy retained. Target testing pending; no GitHub publication by assistant.


### D029 follow-up — continuous verification GPS hold (2026-11-29)

Fix1 target build and user logs confirmed RTC restoration, immediate acquisition, 60.010 s timeout, successful last release, 120 s next timeout, one-hour retry scheduling and prior NVS report recovery. At user request, verification now holds its own named GPS request (`Verification`) for up to 30 minutes per boot, independently of TimeService. The ordinary timeout still releases TimeService ownership; subsequent fresh eligible GNSS UTC may be accepted opportunistically. Release verification ownership after observed GPS synchronization, hardware fault or safety deadline; retry failed cleanup after five seconds. Report first observed UTC/eligible sample, acceptance, RTC readback and final power/UART/guard state. A timeout does not overwrite the last successful completed report. No production service/driver changes, new task, or accelerated timers. Source-presence verification integration remains. Host stub checks pass; target compilation and successful acquisition remain pending.

## D029 follow-up — TimeService cleanup baseline (2026-11-29)

User requested a clean TimeService baseline before separately investigating GNSS reception. Consolidate Fix1 and continuous verification, downgrade the external-success trace to debug, retain startup log, status/error reporting and all functional code. Keep the 30-minute verification hold and NVS reports, automatic inclusion when HardwareVerification.cpp exists (D027). No production GNSS diagnostic messages, new time policies or hardware changes. Earlier target timeout-path results stand; successful UTC, RTC write/readback, periodic correction and further integration tests remain open. User reports no acceptable UTC at the window; cause undetermined. Next discuss separate GNSS debugging (3.12), including NAV-SAT/C/N0, raw UTC flags and receiver/antenna diagnostics if supported, then Stage 4. This is a proposed diagnostic scope, not an implemented feature. Cleanup target build and GitHub update remain user actions.

## D029 follow-up — outdoor verification and final report cleanup (2026-11-29)

Supersedes the proposed mandatory GNSS debugging prerequisite in the preceding follow-up. User outdoor target log (ESP-IDF 6.1.1, fb81940-dirty, build 16:36:40) demonstrates opportunistic UTC after 526.182 s of continuous verification ownership, a 3D fix, 8 satellites used at shutdown, 526 NAV-PVT frames without reported checksum/oversize/UART errors, genuine GNSS RTC write/readback (system and RTC 1795967150), next 23-hour schedule, reset timeout/failure count, and final owner/rail/UART/sleep-guard cleanup. Both current and completed NVS reports were retrieved after completion. A post-success reboot and actual periodic correction/retry execution have not been tested. Receiver tAcc 1033 ns is not measured system-clock accuracy. Retain production acquisition limits despite this single acquisition exceeding 300 s. Keep manual verification and source-presence CMake; print saved reports at startup and final current report once, remove 30 s replay/deadline and leave finished verification inert. Preserve checkpoint and completed keys, boot-time request, safety hold and cleanup retries. Stage 4 is next after local cleanup build and user publication; optional GNSS diagnostics only if warranted. No production changes or GitHub writes in this final cleanup.

## D030 — MeshCore Stage 4.1 native upstream port (approved 2026-11-29)

User approved the eight Stage 4.1 decisions: pin MeshCore `75b04ef06def54b348400cb1b138afb6749ffd4f` and Monocypher `0d85f98c9d9b0227e42cf795cb527dff372b40a4` as Git submodules; keep both upstream trees unmodified; use native ESP-IDF, no Arduino or RadioLib; use PSA AES/SHA/HMAC, upstream bundled Ed25519 key generation/signing/exchange and Monocypher verification; selectively reuse and validate the original watch's minimal Stream and crypto adapters; run one-shot known-answer, packet and identity tests; no task, radio, persistence or BLE in 4.1. Stage 4 is split into 4.1–4.8 per ROADMAP. Source prepared, target build and runtime checks pending. The port's void crypto API fails closed by aborting on unexpected backend error; production entropy and error-recovery policy remain open. See MeshCorePort.md for architecture addendum and exact local submodule setup. No GitHub writes by assistant.

## D030 follow-up — Fix1 and target verification (2026-11-29)

ESP-IDF compilation initially failed with `-Werror=reorder` from upstream Dispatcher.h included by the manual verification. Fix1 marks only the upstream MeshCore `src` include directory SYSTEM PUBLIC; retain the port-local C++ warning exception, preserve application diagnostics and upstream source. User target build and boot then passed (ESP-IDF v6.1.1, cd43444-dirty, build 17:31:40); 28/28 known-answer, identity, packet and pool checks passed in 260 ms, internal heap delta 2364 B with retained verification pool, PSRAM unchanged. See MeshCorePort.md and ROADMAP.md for details and limits. Preserve all tested C++ and CMake code byte-for-byte, retain the one-shot source-presence verification, no new production changes. Stage 4.1 verification gate passed; cleanup awaits user publication. Stage 4.2 scheduling and task architecture discussion is next. Full engine runtime, production entropy, recovery and network integration remain open. No GitHub writes by assistant.

## D031 — MeshCore task, scheduling and application access (approved 2026-11-29)

User published 4.1 cleanup; main tree `8dc9bebe4beccbcb8399dbdd525b2b641ca2d21c` and pinned MeshCore/Monocypher gitlinks verified. User approved the 4.2 task and data access design and requested a full current-state ARCHITECTURE.md rewrite. Implement one permanent unpinned static MeshCore task, initial 16 KiB internal stack and priority 5, independent infrastructure readiness after Startup, nonblocking Main initialization, task-safe snapshots, genuine once-only MeshCoreReady event (persistent readiness authoritative even on overflow), 16-entry value-copy FIFO, four commands per pass, explicit nonblocking rejection, one retained default task notification slot, absolute monotonic deadline and indefinite wait without work. No permanent PM lock, extra task or fixed polling. No production commands or active protocol/LoRa/BLE/storage yet; test fixture gated by the current manual source include, subscription before Startup, deterministic drain gate, test payload/deadline/wake checks only in fixture builds. Implementation choice: short state spinlock protects the private bounded ring and status; ceil/saturating finite tick waits, one tick fairness on backlog. Target verification pending; no claim of real RTOS timing or stack measurement. Full upstream deadline access versus bounded polling remains open for 4.5.

Future UI and Services must read thread-safe bounded snapshots of contacts, channels, config, messages and other MeshCore data; use collection revisions/stable IDs for paged reads. Only owner mutates engine state; UI and companion share authoritative state, not BLE frames internally. Store incoming full message before ID-only MessageReceived, allow independent consumers to retrieve copies, define bounded retention/eviction and recovery after lost notifications separately from companion offline queue. Keep EventBus payloads small and Main callbacks nonblocking; never call LVGL from Main or another worker. Actual getters, message repository, change events and lifetime/storage formats deferred to relevant later milestones. No GitHub writes by assistant.

## D031 follow-up — target verification and fixture removal (2026-11-29)

User target log (ESP-IDF v6.1.1, `8dc9beb-dirty`, build 19:06:04, ELF SHA256 prefix `7f38ed293`) confirms 16/16 instrumented task checks, 0 failures, 1270 ms elapsed, 18 accepted/18 processed/2 intentional rejections/0 pending, 15280 B minimum free worker stack of 16384 B and 334607 B free internal heap. Startup, queue, wake/deadline and EventBus behavior passed within the test scope. Foundation and valid TimeService startup observed. Preserve priority 5, unpinned static 16 KiB stack, 16-entry FIFO, four-command budget, short lock, retained notification and absolute deadline wait. No real command types or network engine yet. User authorized cleanup: remove the temporary macro, header, source-content CMake detection, probes, queue gate, subscriber and test instrumentation from the worker; retain only the fixture-free production path. Replace HardwareVerification.cpp with public-status startup checks using genuine readiness wake and a single bounded timeout; no new API, simulated event, periodic polling or permanent test hook. Keep real MeshCoreReady and future UI access contracts. Obsolete header must be deleted locally since ZIP overlay cannot remove files. Cleanup target regression and publication remain pending. Full protocol scheduling, actual workload stack, secure entropy, radio IRQ and disconnected sleep remain open. No GitHub writes by assistant.


## D031 follow-up — cleanup target verification (2026-11-29)

User log confirms cleanup build and 5/5 public-status checks on ESP-IDF 6.1.1 (`8dc9beb-dirty`, compile 19:13:20, ELF prefix `172258b7e`), 15680 B minimum free worker stack and 335119 B free internal heap. User confirmed GitHub update. No additional instrumented concurrency or disconnected-sleep claim.

## D032 — Native SX1262 adapter and owner lifecycle (approved 2026-11-30)

Reuse current SX1262 driver, 1 MHz SPI and DIO1 direct owner notification. `RadioAdapter` implements upstream `mesh::Radio` without modifying upstream or the hardware driver. MeshCore owns selected/applied profiles and real lifecycle commands; no radio activation without explicit start. SF7–12 only, preamble 32 symbols for SF7/8 and 16 for SF9–12, explicit header, CRC and sync 0x12. Runtime profile remains volatile until 4.4. Config is hardware-valid, not a regulatory authorization. Airtime integer rational formula rounds up and matches driver's LDRO condition; score follows upstream SF thresholds and length penalty. CAD errors/pending RX fail closed, final TX requires CAD even if upstream preflight is disabled. A clear/busy result is reused for the immediate attempt within 10 ms, invalidated on new owner pass/operation. CAD is not proof of no mid-packet reception; evaluate driver support before production network activation. No invented noise-floor or AGC capability.

TX starts asynchronously with airtime-derived hardware timeout (ceil(1.5 × airtime) + 20 ms; driver has its existing extra software margin). Terminal failure is never successful `isSendComplete`; retain result until finish/abort and update raw counters. Raw-stage worker owns completion; 4.5 must integrate the shorter upstream Dispatcher expiry and failure reporting explicitly, not assume its private timers match this adapter. Fault stops/shuts down radio, preserves task and status; one rollback attempt for hardware reconfiguration failure after successful shutdown; explicit restart, no automatic recovery loop. Lifecycle results are a latest-operation revision snapshot, not per-request correlation; defer correlated completion to actual multi-client API. Shared public value types are in MeshCorePort/include to avoid a reverse component dependency. No periodic polling or permanent sleep guard. The single temporary verification source supplies a weak owner hook; remove declaration/calls at cleanup. It is receive-only by default; TX or abort is opt-in for an isolated permitted link. Target and disconnected sleep evidence pending. No code committed/pushed by assistant.


## D033 — VBUS-based light-sleep protection (approved 2026-11-30)

User observed Windows USB device-not-recognized after disconnected battery operation; POWER-key workaround did not restore USB, RESET did. User reports reconnection succeeds when `config.light_sleep_enable = false`. Restore true and retain SDK host-connection protection. System owns one permanent PM lock handle (`ESP_PM_NO_LIGHT_SLEEP`, `usb_vbus`), acquired before enabling automatic sleep; hardware coordinator supplies cached PMU state after AXP2101 init and after existing loop processing. No new driver dependencies or sampling, no EventBus subscription, no extra task or periodic polling. A valid charger-connected sample holds the lock; a valid disconnected sample releases it; invalid state holds/acquires conservatively until valid battery-only state. Repeated samples never increment/decrement the lock again. DFS remains 80–160 MHz. The existing charger-connected field represents valid PMU VBUS input, not raw USB enumeration; power-only charging also holds the guard. PM error handling retains the critical System startup/runtime failure policy. This is a proposed permanent policy correction, not proof of USB recovery: host may already have failed enumeration while the CPU was asleep, and USB peripheral re-enumeration may require separate investigation. Target verification with repeated reconnects, preserved counters and actual battery sleep remains required. No USB driver reset, radio driver change, NVS logging or GitHub write in this fix.

## D032/D033 follow-up — local TX, abort and final verification (2026-11-30)

User logs: Windows ESP-IDF 6.1.1 target builds with System VBUS guard reached ready and 10/10 lifecycle checks. TX build ELF `704b4b51e...`: free CAD, one TX started 1685 ms, success and restored RX 2015 ms, sent=1/errors=0/timeouts=0, followed by two raw RX packets. Abort build ELF `86decf484...`: explicit abort restored RX at 1697 ms; two subsequent RX packets. Minimum free worker stack 14592 B in lifecycle run. No independent peer reception available. This establishes local radio completion and post-TX/abort RX, not verified radiated bytes or bidirectional protocol.

User reports D033 target firmware still cannot reconnect USB after disconnected sleep. Retain the System VBUS guard and automatic light sleep; do not globally disable sleep or keep USB as a mandatory verification path. User agreed to defer actual disconnected sleep/wake to BLE companion milestone 4.6 and leave USB enumeration open. Independent RF byte verification and actual busy-channel TX prevention move to 4.5 when peer/controlled traffic is available; CAD error/busy rejection already simulated.

User approved final 4.3 verification build: GPIO47 remains the radio's dedicated reset output, held low on shutdown; only configure once, reuse on restart rather than reserve the same ESP-IDF output twice. Driver logs distinguish actual timeout IRQ from software deadline expiry and IRQ-read failure. Preserve RF settings, 1 MHz SPI and normal airtime-derived TX timeout. Temporary private friend and shared TX-start helper allow a single 10 ms hardware timeout test (13 B estimated 313 ms in test profile), opt-in only on a permitted isolated test link; no retries, CAD gate unchanged. Require both the hardware timeout IRQ log and adapter timeout accounting/return to RX to call hardware timeout verified. No forced timeout in normal production. Main observes successful restart before arming owner test and explicitly waking worker once; avoids race with TX changing the latest state before Main reads the restart result. Remove weak hook, one-shot private wake, fixture friend and all raw test controls in cleanup.

SD check uses existing Main owner APIs, card detect/request, 16 short finite read-only Sessions separated by 15 s absolute deadlines, root directory checks and optional `RFTEST.BIN` (1 MiB patterned file, 64 KiB per round). No automatic creation, writing or formatting of test data. No wait on another task or lock across an interval; always close handles and release request, one bounded retry if release failed and ownership retained. Missing card/file are explicitly skipped or root-only; no traffic during mounted window is inconclusive, and packets during that window are not proof of exact simultaneous SPI contention. No new task, periodic production poll or public test opcode. Final hardware verification and cleanup not yet completed; no GitHub write.

## D032 follow-up — timeout recovery and mandatory release cleanup (2026-11-30)

User target ELF `72ba0ed61...`: lifecycle 10/10, restart without GPIO47 conflict, 14624 B free worker stack. 10 ms forced TX produced invalid IRQ response rather than confirmed timeout; adapter failed safely, restored RX, sent=0/errors=1/timeouts=0. SD 16/16 root-only sessions, 13 raw RX/0 errors in mounted window, clean release, unmount and power-off. Bulk file absent, no exact SPI contention proof. Add TX-specific invalid IRQ raw-response diagnostics and one STDBY_RC transition without clearing IRQ flags; bounded strict reread accepts only validated timeout flag to resolve initial invalid response. Preserve original error for all other recovery outcomes, no automatic RF resend. Host driver/adapter/fixture simulation passed; target retest and normal TX regression pending. No change to SD, System, public radio API or normal TX timing.

User explicitly requires removal of temporary test code before GitHub upload. This is a mandatory release gate for 4.3 and subsequent milestones, not merely a recommendation: remove the temporary verification source, weak owner hook, fixture-only friend and timeout override, handshake and private wake, SD test and temporary diagnostics/dependencies; preserve real production APIs and driver fixes; build and run fixture-free regression and update docs. No commit/push/upload without explicit authorization. Record unresolved/deferred tests separately.


## D034 — Mandatory removal of test code before publication (user instruction 2026-11-30)

Supersedes D027 and any earlier instruction to retain verification files or conditional integration in GitHub. All temporary milestone test code and instrumentation must be removed before any upload. Preserve production fixes, document evidence, perform fixture-free target build/regression and require explicit publication authorization.

The 10 ms forced TX retest on ESP-IDF 6.1.1 returned `A6 A6 02 00` on all three original IRQ reads. One STDBY_RC transition allowed the strictly validated reread to return 0x0200. TX terminal=4, RX restored=1, sent=0, errors=1, timeouts=1; later a 46 B packet was received. The subsequent normal TX regression started at 1688 ms, completed/restored RX at 2018 ms, terminal=2, sent=1/errors=0/timeouts=0, followed by a 92 B packet. Both runs passed lifecycle 10/10 with 14624 B free worker stack and no GPIO47 conflict. Local TX completion is not independent peer reception.

The production cleanup removes `hardware/hardware/HardwareVerification.cpp`, the weak owner hook, the one-shot test wake, fixture friend and forced-timeout helper, temporary SD checks, conditional CMake selection/definitions and test-only dependencies, and raw IRQ-byte diagnostics. Preserve dedicated GPIO47 reset configuration, bounded STDBY_RC/validated timeout recovery, useful terminal-error logs, ordinary airtime-derived TX, owner mailbox/notification/deadline behavior, raw RX drain/statistics, and System VBUS policy. No automatic radio/SD activation, test TX, simulated events or test polling at startup. The raw-stage drain deliberately discards frame contents after updating statistics; full protocol handling comes in 4.5.

Cleanup host regression: actual production driver, adapter, worker, application coordinator, System and hardware coordinator compiled with GCC C++17 `-Wall -Wextra -Werror` against temporary interface stubs. Driver simulation passed 12 terminal scenarios plus abort/CAD/restart/RX assertions. Adapter checks passed off/unconfigured startup, select, reset failure/retry, four restarts, invalid send, busy CAD rejection, unchanged airtime-derived timeout, successful TX, RX, abort, software-deadline accounting and stop. Actual worker/coordinator code under synchronous simulated scheduling passed radio-off startup, indefinite idle wait, mailbox configure/start, raw RX drain, restart and stop. VBUS guard passed USB, battery and invalid startup and ten repeated/transition samples per run. Symbol/source scans found no temporary owner verification path. These are host control-flow/interface checks only; no ESP-IDF target build or actual RTOS, RF, SD or sleep evidence for the cleanup build. No host files are included.

Target cleanup build and publication pending.
