# Firmware architecture

**Project:** `meshcoreWatchUltraV2` — LilyGO T-Watch Ultra, ESP32-S3, native ESP-IDF v6.1.1  
**Repository:** [zebbel/meshcoreWatchUltraV2](https://github.com/zebbel/meshcoreWatchUltraV2), `main`  
**Status:** 4.1–4.4 target verified and published by user. 4.5 native BLE companion, PSRAM, automatic LoRa/BLE startup, expanded local commands and Services bridge are implemented and target-tested; final consolidated cleanup awaits production startup regression and publication authorization. Protocol engine/messaging is 4.6, public application API 4.7, headless regression 4.8. WatchUI remains future work.

This document describes the current design and its agreed extension boundaries. See [DECISIONS.md](DECISIONS.md) for rationale/history, [ROADMAP.md](ROADMAP.md) for actual verification results and remaining work, and [DEVELOPMENT.md](DEVELOPMENT.md) for development rules. The original `meshcoreWatchUltra` repository is a read-only reference, not the basis for wholesale migration.

## 1. Principles and layer dependencies

- Headless MeshCore must work independently of the watch UI and phone. Each component owns its implementation and exposes narrow public interfaces.
- Single authoritative owner of mutable state. Consumers pull thread-safe copies of current state, send commands to the owner, and receive discrete occurrence notifications through one common EventBus.
- Native ESP-IDF components; no Arduino framework, RadioLib, or EEZ Flow runtime. Preserve original third-party sources and pin dependency revisions.
- No circular application dependencies, hidden peripheral initialization or UI access from a background task.
- Event-driven execution, bounded processing and natural wake sources. Monotonic time for deadlines, UTC for calendar/protocol timestamps.

| Layer | Responsibility | May depend on |
|---|---|---|
| Core | Startup, EventBus, Main Scheduler | ESP-IDF only |
| Hardware | Device communication, physical resources, interrupts, hardware-level state and timing | Core, ESP-IDF |
| MeshCore | Worker, native upstream port, future protocol state and native companion application protocol | Core, Hardware, third-party libraries |
| Services | TimeService, future GPS policy, position synchronization and notifications | Core, Hardware, MeshCore |
| WatchUI | Future LVGL screens, rendering, UI state and input/display policy | Core, Hardware, MeshCore, Services |

Dependencies are downward only. Service-to-MeshCore integrations needing a reverse call must use an agreed injected interface rather than a circular dependency. Application-specific dependencies remain to be agreed in the appropriate milestone. Hardware coordinator has no verification dependency on MeshCore, Services or optional peripherals in the production source.

## 2. Source organization

Current project structure (implementation files and headers omitted for brevity):

```text
meshcoreWatchUltraV2/
├── main/                          # Layer init/loop entry point
├── core/
│   ├── core/
│   ├── EventBus/
│   ├── Startup/
│   └── Scheduler/
├── hardware/
│   ├── hardware/
│   ├── System/
│   ├── NVS/
│   ├── board/
│   ├── AXP2101/
│   ├── XL9555/
│   ├── SX1262/
│   ├── SD/
│   ├── PCF85063A/
│   ├── Bluetooth/
│   └── MIA_M10Q/
├── meshcore/
│   ├── meshcore/                  # Coordinator, MeshCoreTask, CommandQueue
│   ├── MeshCorePort/              # Upstream sources, compat/, crypto/, radio/RNG adapters
│   ├── MeshCoreStorage/           # NVS identity and SD serialization
│   └── MeshCoreCompanion/         # Native BLE transport and binary configuration protocol
├── services/
│   ├── services/
│   └── TimeService/
├── watch_ui/
│   └── watch_ui/                 # Coordinator only
├── third_party/
│   ├── MeshCore/                  # Git submodule
│   └── Monocypher/                # Git submodule
├── docs/
├── CMakeLists.txt
├── partitions.csv
└── sdkconfig.defaults
```

Root CMake discovers the five layer directories. Each layer has a coordinator component; internal components declare explicit CMake requirements. `MeshCorePort` references selected sources in `third_party/` without editing them. Do not create placeholder components for future peripherals or services.

## 3. Application lifecycle

The ordinary application entry point is `main/main.cpp`; optional verification selects its isolated alternative. Initialization runs in Main in the order Core → Hardware → MeshCore → Services → WatchUI. Then Main repeatedly calls their `loop()` functions in Hardware → MeshCore → Services → WatchUI → Core order. Core dispatches EventBus last and performs the Main wait. There is no protocol execution in Main's `meshcore::loop()`. Main is exclusively a layer coordinator; no companion-specific calls or includes. Services binds the narrow companion platform callbacks during `services::init()` before Startup release, and processes its time bridge around the ordinary TimeService pass inside `services::loop()`.

Core initializes the persistent Startup event group, Main Scheduler and EventBus before any worker is created. The hardware coordinator initializes only System, NVS, board, AXP2101 and XL9555. Consumers initialize other hardware as required; TimeService initializes RTC and restores valid time during Services initialization. The MeshCore coordinator creates its worker during MeshCore initialization, but does not wait for readiness. WatchUI is currently only a coordinator.

On the first `core::loop()` after all layer initialization returns, Core releases Startup permanently and queues `SystemReady`. All workers created before release must wait at the barrier before normal owner-context initialization. Main must not wait on a worker that is blocked on Startup. `SystemReady` is informational; `startup::is_ready()` is authoritative. Optional features handle their own independent availability and faults.

The MeshCore worker has independent `off`, `waiting_for_startup`, `initializing`, `ready`, and `fault` states. `meshcore::get_status()` returns a synchronized copy. `State::ready` means valid identity and worker infrastructure, including when SD is missing. `is_ready()` / `Status.runtime_ready` means SD loaded and independent LoRa/BLE startup attempts complete, including after explicit reload. The worker publishes `events::MeshCoreReady` once at runtime readiness; failed event publication is visible in status and does not undo readiness. Main is explicitly woken for status availability. See [MeshCoreTask.md](MeshCoreTask.md) and [STARTUP.md](STARTUP.md).

## 4. Execution model

| Application task | Lifetime / configuration | Owns |
|---|---|---|
| Main (`app_main`) | ESP-IDF main task, no requested affinity in defaults | Layer init/loops, AXP2101 processing, TimeService, EventBus dispatch, Main Scheduler |
| MeshCore | Permanent; unpinned; static 16 KiB internal stack, priority 5 initially | Task, PSRAM runtime/mailbox, SX1262, native companion and data/persistence; future protocol engine |
| GPS | On demand; core 1, 5120-byte stack, priority 4 | MIA_M10Q UART, UBX processing, receiver resources and snapshots |
| WatchUI | Planned; no task yet | All LVGL operations, rendering, UI state and input interpretation |

The GPS worker's pinning is a narrow hardware exception: UART interrupt allocation and freeing must occur on the same core. Other application tasks remain unpinned by policy. ESP-IDF/NimBLE internal tasks are not additional application tasks. No separate LoRa, companion, storage, verification or watchdog task is introduced. Task priorities and stack sizes are initial values, to be measured with real workload. No hardware callback may invoke LVGL or directly change MeshCore engine state.

## 5. Communication model

### Current state: pull

Cached getters return value copies or fill caller-owned bounded buffers. They do not perform I/O, expose mutable pointers, or wait for an owner command. A driver operation explicitly documented as a physical probe (e.g. SD detect) is not a cached getter. Short synchronized memory copies may use a critical section for internal-only state; MeshCore task-only copies/mutations use a static mutex for PSRAM-backed data; no SPI/I2C, filesystem, EventBus callbacks or LVGL while holding the state lock.

**Agreed future MeshCore data contract:** WatchUI and Services access authoritative node identity (public fields only), contacts, channels, configuration, statistics, recently heard nodes, messages and delivery state via thread-safe public getters. Companion and UI do not have separate authoritative contact/channel/settings databases. Use indexed or stable-key access and bounded pages for collections; collection revision counters allow a reader to detect changes across reads and retry without holding a lock across rendering. Expose sanitized application records, not upstream pointers, private identity keys or unrelated secrets. Concrete types, limits and memory ownership are deferred to the relevant integration milestones.

### Commands: request owner actions

Actions modifying MeshCore state execute in the MeshCore task, whether requested by Main, Services, UI or the BLE companion. The 4.2 private mailbox uses a fixed 16-entry typed value-copy FIFO and drains at most four commands per pass. Submission does not wait for queue capacity, may briefly acquire the task state mutex, reports invalid state or queue full, and signals the owner only after successful enqueue. Acceptance means queued, not executed or delivered. The queue/state lock protects only bounded memory operations. 4.3 adds configure/start/stop/restart radio commands and public status/configuration getters. The radio snapshot distinguishes selected vs applied profile, runtime state, raw RX/TX/CAD statistics and last executed lifecycle operation with a monotonically incremented revision and result. This last-result snapshot is not a per-client completion queue; future concurrent clients need correlated command results. Larger payloads require explicit ownership and lifetime, not temporary pointers. 4.4 adds copied settings/contact/channel commands, separate latest data-operation result and revision-checked record getters. All SD mutations are RAM-first and batched. 4.5 adds companion lifecycle commands and owner-only synchronous configuration actions (BLE requests do not enqueue back into their own worker). BLE time synchronization uses a Services-owned ticket/completion bridge.

### Events: discrete occurrences

All layers share the fixed-size typed [EventBus](EVENTBUS.md). Its current limits are 64 queued events, 32 subscriptions, 16 dispatches per Main pass and a maximum 32-byte event object. Events are trivially copyable value payloads. Task-context producers enqueue, then signal Main. ISR code only signals the relevant task. Subscriptions are owned by Main; callbacks execute there, are bounded, and must not mutate registries during dispatch. A callback needing UI work notifies WatchUI rather than invoking LVGL. Check rejected publications and define producer-specific recovery. Initial/current state remains queryable; do not broadcast every state sample.

Future message delivery: store the complete incoming message before publishing `MessageReceived{message_id}`. EventBus transports the ID, not text or a mutable pointer. Interested consumers pull an immutable message copy using its identifier. Phone delivery, WatchUI display, notification handling and future persistence must be independent: one consumer retrieving a message must not consume it for the others. Provide a revision/cursor or equivalent query mechanism for recovering from lost notification events. Retention must cover asynchronous retrieval; define stable IDs, eviction/overflow reporting, bounded capacity and any durable history in 4.6/4.7 before implementing them. The upstream companion offline queue must not be the sole application message repository. No actual message repository or message getter exists yet. Collection revisions and optional compact change notifications for contacts/channels/config are agreed principles; no speculative events beyond the genuine `MeshCoreReady` are added now.

## 6. Scheduling and synchronization

All deadlines use the monotonic `scheduler::now_us()` (`esp_timer_get_time`). UTC changes cannot move them. Main alone submits absolute deadlines to the Main Scheduler on every pass; a retained binary semaphore combines task/ISR wake signals and earliest-deadline waiting. Work that remains immediately due gets a one-tick fairness delay. No fixed Main polling fallback. See [SCHEDULER.md](SCHEDULER.md).

MeshCore has a separate owner loop and wait: drain bounded commands, execute bounded owner work, evaluate deadlines, check remaining work, then wait using the default FreeRTOS task notification index. Producers enqueue before notifying; the signal is retained across the check-to-wait race and coalescing is safe because the mailbox/status remains authoritative. If commands remain, yield for one tick and continue. Absolute 64-bit deadlines convert to finite ticks with ceiling and saturation, reserving `portMAX_DELAY` for indefinite waits. Re-evaluate the absolute deadline after every wake; unrelated notifications never postpone it. The worker does not use Main's wait/deadline API. No periodic fallback or permanent PM guard is introduced. `meshcore::loop()` stays empty.

4.3: SX1262 DIO1 uses the default owner-task notification. The worker drains at most four RX frames per pass, checks asserted DIO1 before waiting and retains the absolute driver TX deadline. Raw-stage TX is finalized on terminal success/failure, RX restored, and failures counted separately. The worker also includes the storage dirty deadline in its wait (4.4); due SD writes defer while TX or latched RX needs service. No periodic RX status query or idle CAD scan. Full protocol execution will replace the raw-stage drain in 4.6. BLE wake callbacks notify the same owner without invoking the protocol inline. Owner handles bounded BLE work and includes response/time/submission deadlines in its wait; no additional periodic polling. Reserve the default notification slot for the worker wake mechanism; other adapters may not consume it. Upstream MeshCore's `MillisecondClock` must derive wrapping 32-bit milliseconds from the monotonic clock. Upstream Dispatcher contains private TX/CAD/calibration and delayed packet deadlines; companion code adds ACK and deferred writes. `hasPendingWork()` is not a complete deadline interface. A bounded protocol polling cadence or a deliberate upstream deadline API decision remains open for 4.6. No claim of full event-driven protocol timing until that decision and tests.

## 7. Hardware architecture

| Component | Current responsibility / owner |
|---|---|
| System | ESP-IDF system/PM setup, DFS, automatic light sleep and USB protection |
| NVS | Internal flash namespace/handle API, explicit commits |
| board | Pin assignments, I2C0, SPI2, shared SPI gate, global GPIO ISR service |
| AXP2101 | PMU registers, rails, cached battery, charger/POWER IRQ processing in Main |
| XL9555 | Named expander functions, antenna select, SD detect, safe display/haptic defaults |
| SX1262 | Single-owner driver, continuous RX, async TX and bounded CAD; MeshCore task owns lifecycle; automatic RX startup after loaded dataset, independent stop/start |
| SD | Named request/release, on-demand mount/power, exclusive filesystem sessions |
| PCF85063A | RTC read/write and calendar validity; TimeService controls clock policy |
| Bluetooth | Shared native NimBLE stack, named consumer lifecycle, bounded per-transport binary queues |
| MIA_M10Q | On-demand GPS worker, UBX configuration/NAV-PVT, coherent position and UTC snapshots |

Optional drivers control their own resources, bus registration, interrupts and wake sources; consumers control when the driver is needed. Failure rolls back acquired resources where possible and reports cleanup errors. Reinitialize only after safe shutdown; no generic resource manager. Unused optional peripherals remain off.

Board owns I2C0 and SPI2; drivers never reinitialize them. I2C device-local compound operations are protected where necessary; ESP-IDF serializes bus transactions. SX1262, SD and future NFC share SPI2; use the nonrecursive Board SPI gate before native bus acquisition for compound operations. Never call another SPI peripheral or wait on another task during an SD session. Board installs the non-IRAM GPIO ISR service exactly once; drivers add/remove their own handlers and configure natural wake sources. The future display has a dedicated QSPI bus. AXP2101 is sole PMU IRQ owner; future Buttons consumes the decoded short POWER event, not PMU registers.

Bluetooth supports up to two independently registered named transports, one BLE connection, shared configuration, secure pairing/bonding and per-consumer service/RX/TX UUIDs. Each transport has bounded RX/TX frame queues (12 entries, up to 258 bytes per frame); task-safe `receive`, `can_send`, `send`, status getters and nonblocking wake callbacks. Stack and advertising are started on demand; authenticated/encrypted connection and subscription readiness govern transfer. Send acceptance is not peer delivery. Final consumer release stops the stack. Generation-bound transport APIs atomically reject stale session traffic; the native companion adapter requests the driver automatically after loaded data. Pairing UI and official app compatibility remain to be verified. See [Bluetooth.md](Bluetooth.md).

GNSS has up to eight named consumers; first request powers the receiver, sets UART1 38400 baud, configures UBX NAV-PVT and acquires the required light-sleep guard. The worker publishes cached position and resolved UTC independently, with availability/currentness and age checks. Final release stops UART, powers down and releases the guard, preserving the backup rail; cleanup failure may retain ownership for retry. This is hardware acquisition, not service policy. See [MIA_M10Q.md](MIA_M10Q.md). Other driver-specific contracts are in their component docs.

## 8. MeshCore architecture

`meshcore/MeshCorePort` is an explicit native build of the portable upstream MeshCore engine, packet/identity/utility code and packet manager. Git submodules remain unmodified:

| Dependency | Pinned revision |
|---|---|
| MeshCore | `75b04ef06def54b348400cb1b138afb6749ffd4f` |
| Monocypher | `0d85f98c9d9b0227e42cf795cb527dff372b40a4` |

Compatibility headers adapt AES-128, SHA-256 and HMAC to ESP-IDF PSA Crypto. Bundled upstream Ed25519 performs generation, signing and shared-secret calculation; Monocypher verifies signatures. Preserve wire format and private-key representation. Minimal `Stream` compatibility is scoped to the port. Unexpected backend failures abort rather than returning incorrect crypto results; the native RNG adapter seeds SHA-256 HMAC-DRBG once using ESP32-S3 internal entropy before Bluetooth/Wi-Fi/ADC use. Upstream header paths are SYSTEM PUBLIC for consumer warning isolation; application warnings remain enabled. Do not use the broken upstream signature verification alternative. See [MeshCorePort.md](MeshCorePort.md).

The `meshcore` layer owns the worker and application boundary, separate from upstream compatibility. `MeshCorePort/RadioAdapter` implements `mesh::Radio` using the existing SX1262 driver. MeshCore owns radio profile, lifecycle, CAD, airtime and raw TX outcome handling. Production automatically selects/starts the stored radio profile and starts the companion independently after a valid identity and loaded SD dataset. The owner holds the identity and live dataset in an explicitly PSRAM-allocated Runtime. There is no protocol engine object yet; the companion handles real configuration, local telemetry and read commands only. Configured manual coordinates and GPS-source/share policy are persisted; the GPS driver supplies current cached fixes only. A dedicated hardware MCU temperature component reads on demand and disables/uninstalls the sensor after use. No telemetry command starts GPS. Network-dependent policies are saved but not enforced until 4.6. Optional noise-floor/AGC interfaces are unsupported, and CAD does not provide reliable mid-packet detection. RNG/storage and native companion are implemented; Services-bound UTC reads/phone updates are used in 4.5, full protocol clock adapter and deadlines follow in 4.6. See [RadioAdapter.md](RadioAdapter.md). Validate untrusted packet lengths before upstream APIs that assume sufficient buffers. Actual routing, messaging and full protocol scheduling remain 4.6 tasks. The official companion wire protocol is an external interface, not the internal UI API.

## 9. Background services

TimeService is Main-owned and exclusively writes native system UTC and PCF85063A. Restore valid RTC at startup; if invalid, request GPS after Startup release. Runtime reads use the native system clock and a validity/status snapshot. Compare RTC/system every 15 minutes; correct system if absolute difference exceeds two seconds, without routinely rewriting RTC. Accepted external UTC updates both clocks; if RTC write fails, preserve valid system time and avoid stale RTC restoration until repaired. Phone time is submitted via the task-safe mailbox only by an authorized caller; queued does not mean applied.

GPS time sync uses a 23-hour interval after success/valid RTC boot, one-hour retry after failure, initial 60-second acquisition doubling up to 300 seconds with valid system time or 900 seconds when invalid. Accept fresh resolved UTC with confirmation when available and the agreed accuracy threshold, independently of position; opportunistic synchronization can use an already active receiver once per generation under TimeService policy. Success resets retry interval. Release only the service's own GPS request; retry cleanup if needed. No persistent synchronization history, dedicated TimeService task, timezone policy or fixed polling. See [TimeService.md](TimeService.md) for exact status and timing contract. Services-owned companion platform bridge connects authenticated phone time commands to the existing TimeService mailbox and checks completion after its normal pass.

Future services: application GPS acquisition and position synchronization, message notifications, and power/application policies as necessary. They use public interfaces and do not duplicate peripheral ownership, protocol state or UI state.

## 10. Persistent storage

Current flash partition table: 64 KiB NVS, 4 KiB PHY, 15.75 MiB factory application and 128 KiB coredump on 16 MiB flash; no OTA. 8 MiB PSRAM is enabled; internal memory reservation supports DMA/internal allocations. MeshCore explicitly allocates one persistent PSRAM Runtime (store, identity/RNG, radio adapter, mailbox, companion buffers); failure faults MeshCore, no internal fallback. Internal static task stack/control block, mutex, small snapshots, ISR/DMA and NimBLE resources remain internal. Future large protocol buffers use PSRAM. NVS owns the generic adapter, callers own namespaces/formats, commit checked mutations, close handles and never automatically erase the partition. No raw unstable-layout structures for durable records.

SD mounts `/sdcard` only with named requests. Each successful request requires a matching release. Files/directories are opened and closed inside an exclusive `hardware::sd::Session`; standard VFS access, no automatic formatting or remount. Detect physical removal and report unavailable; final cleanup releases power. See [NVS.md](NVS.md) and [SD.md](SD.md).

The MeshCore task creates/loads the upstream 96-byte private+public identity from existing NVS namespace `meshcore`, key `identity`. Generation is committed immediately; invalid or unreadable existing identities fault the worker and are never silently replaced. The public snapshot contains only public key, validity, creation status and error. The owner seeds HMAC-DRBG via temporary ESP32-S3 entropy before RF/ADC initialization; no continuous entropy peripheral.

All mutable MeshCore records live in PSRAM and persist exclusively under `/sdcard/meshCore/`: `settings.bin`, `contacts.bin`, `channels.bin`. The native value records have 200 contacts and 16 stable channel slots, preserve upstream field meanings and omit derived shared-secret caches. Bluetooth pairing and authentication (including PIN management) belong to hardware/Bluetooth, not MeshCore settings. Channel snapshots omit secrets. Shared secrets are recomputable from the identity and contact public keys; protocol caching will be integrated with upstream in 4.6. Defaults include the verified 4.3 radio profile, Public channel, no repeat or position sharing. Successful initial SD load automatically starts LoRa and BLE. Missing/unreadable SD leaves identity available but gates radio/BLE start and dataset modifications until explicit `reload_storage()` succeeds. Live removal preserves RAM and later writes retry; card serial comparison is a best-effort accidental replacement guard. No hot replacement of a loaded dataset.

All settings, contact and channel changes mark independent dirty bits. The first dirty change arms a compile-time configurable 30-minute monotonic deadline; later changes do not postpone it. At expiry the owner requests SD once, performs a session with direct destination-file writes, flush/fsync/close, and releases SD. Successful file writes clear only their own bits; failures retain dirty RAM and schedule a retry after the same interval. No clean-data polling, extra storage task, temporary files, backups, checksums, journal or recovery. Simple version and size/field bounds protect parsing; interruption can damage a file or lose uncommitted changes. SD channel keys are unencrypted, as is NVS unless independently secured. See [MeshCoreStorage.md](MeshCoreStorage.md).

## 11. Power management

System configures 80–160 MHz DFS, ESP-IDF tickless idle and automatic light sleep, retaining USB Serial/JTAG connection protection. System owns one additional `ESP_PM_NO_LIGHT_SLEEP` lock (`usb_vbus`), acquired before enabling automatic sleep at boot. The hardware coordinator passes the initial and subsequent cached AXP2101 `BatteryState.valid` and `charger_connected` samples to System, immediately after PMU initialization and each existing PMU loop pass. Valid USB power or unknown power state holds the lock; a valid battery-only state releases it. No dependence on EventBus delivery, additional physical sampling, artificial timer or task. The driver reports valid charger/VBUS input, not USB host enumeration. DFS remains enabled on USB; power-only chargers also prevent sleep. This protects the enumeration window after VBUS detection but does not itself reset or re-enumerate USB Serial/JTAG. USB reconnection and battery-powered BLE operation were confirmed by the user in 4.5; successful light-sleep counts/residency and specific IRQ wake causes remain unmeasured. Eligibility is not proof of actual sleep. Main and MeshCore block when idle, permitting the RTOS to idle. Drivers manage their own necessary PM locks and physical wake sources, not a blanket application lock. The VBUS lock is a System power policy, not a radio dependency. PMU GPIO7 is active-low natural wake, SX1262 DIO1 supports wake on high, GNSS UART worker holds a no-light-sleep guard only while needed. BLE uses its validated modem-sleep configuration with main XTAL retained during light sleep. Preserve the existing power configuration and evaluate actual disconnected behavior and radio/BLE/GPS coexistence in integration. No current measurement requirement or artificial wake timer. Future UI owns display inactivity, not global system sleep.

## 12. Failure handling and verification boundary

Critical foundation initialization failure (Core/EventBus, System, NVS, board, AXP2101, XL9555) prevents normal startup. Optional failures disable their feature, report explicit state and preserve unrelated functionality: MeshCore task creation, radio, SD, BLE, RTC, GNSS and future UI/peripherals. Storage and radio recovery specifics remain driver/consumer contracts. Do not hide queue overflow, silently replace identity, erase storage or suppress SDK assertions to recover.

The dedicated `hardware/hardware/HardwareVerification.cpp` is retained under the clarified D034. An explicit CMake opt-in selects it as an alternative Main entry point; normal production builds use `main.cpp` and the Main platform bridge and contain no fixture code, hooks, test commands, simulated events or test polling. Remove test-only instrumentation from production components before publication. Radio shutdown retains the dedicated reset output low. A TX IRQ invalid-response failure may perform one STDBY_RC transition and validated IRQ reread without clearing flags; only confirmed timeout resolves the original error. No RF retry or fabricated success. Results and open regressions belong in ROADMAP; see [DEVELOPMENT.md](DEVELOPMENT.md).

## 13. Future architecture and headless exit criteria

Complete Stage 4 before watch-specific UI hardware: radio adapter, secure persistent identity/storage, BLE companion and configuration, protocol engine and messaging, public application data APIs, then full headless integration/regression. Headless exit requires LoRa send/receive, smartphone companion communication, identity/settings/contact retention across restarts, cross-task responsiveness, storage/radio coexistence and functional sleep/wake. See ROADMAP for milestone order and test gates.

Deferred hardware: Buttons, BHI260AP motion, CO5300 display, CST9217 touch, DRV2605 haptics, NFC/audio as agreed later. Deferred WatchUI: dedicated owner task, LVGL, EEZ Studio used solely for generated visual screens, handwritten C++ UI logic, navigation, pairing/settings/notifications, display inactivity and safe hidden redraw before reveal. Designer/generated files remain separate; no manual edits to generated code or EEZ Flow runtime. UI will use the MeshCore getters, commands and event-to-task handoff defined above. Failure or absence of display must not stop background operation.

See [MeshCoreCompanion.md](MeshCoreCompanion.md) for the current native BLE command subset, security/session boundaries and target verification procedure.
