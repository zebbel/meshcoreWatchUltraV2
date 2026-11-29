# Firmware architecture

**Project:** meshcoreWatchUltraV2  
**Repository:** https://github.com/zebbel/meshcoreWatchUltraV2  
**Reference:** https://github.com/zebbel/meshcoreWatchUltra (read-only reference)  
**Platform:** LilyGO T-Watch Ultra, ESP32-S3, ESP-IDF v6.1.1  
**Status:** Stage 4.1 native upstream MeshCore port and Fix1 verified on ESP-IDF v6.1.1 (28/28 target checks). Hardware prerequisites and core TimeService synchronization have initial target verification; remaining integration checks are tracked in ROADMAP.md. Next: Stage 4.2 task and scheduling architecture discussion.

## Principles

Build a new firmware from an empty ESP-IDF project. Reuse proven algorithms and hardware knowledge deliberately; do not patch or automatically import the old architecture. The background firmware must operate independently of the UI. Each layer owns its internal implementation and exposes a public interface. No circular dependencies. EEZ Studio is a visual LVGL designer only; all UI logic is handwritten C++.

## Target layout

```text
meshcoreWatchUltraV2/
├── main/
│   ├── main.cpp
│   └── CMakeLists.txt
├── core/
│   ├── core/
│   ├── EventBus/
│   ├── Startup/
│   └── Scheduler/
├── hardware/
│   ├── hardware/
│   ├── board/
│   ├── AXP2101/
│   ├── BHI260AP/
│   ├── Bluetooth/
│   ├── Buttons/
│   ├── CO5300/
│   ├── CST9217/
│   ├── DRV2605/
│   ├── MIA_M10Q/
│   ├── NFC/
│   ├── NVS/
│   ├── PCF85063A/
│   ├── SD/
│   ├── SX1262/
│   ├── System/
│   └── XL9555/
├── meshcore/
│   ├── meshcore/
│   └── MeshCorePort/
├── services/
│   ├── services/
│   ├── GPSService/
│   ├── Notifications/
│   ├── PositionSync/
│   ├── PowerManagement/
│   └── TimeService/
├── watch_ui/
│   ├── watch_ui/
│   ├── designer/
│   └── generated/
├── third_party/
│   ├── MeshCore/
│   └── Monocypher/
├── docs/
├── CMakeLists.txt
└── sdkconfig.defaults
```

This is the target organization, not the current repository tree. Create components as needed. NFC is reserved for future support. MeshCore, services and UI internal subdivisions are provisional until their milestones. External libraries belong in `third_party/` or ESP-IDF `managed_components/` when required.

## Layer responsibilities

| Layer | Owns | Must not own |
|---|---|---|
| Core | Shared infrastructure, EventBus, startup synchronization, Main waiting | Application decisions or device drivers |
| Hardware | Peripheral communication, hardware state, interrupts, hardware-level timing | UI, MeshCore protocol, application policies |
| MeshCore | Protocol, routing, messages, contacts, companion protocol | UI, physical bus implementation |
| Services | GPS acquisition policy, time, position sync, notifications, system power management | Screen navigation or rendering |
| Watch UI | LVGL, input interpretation, screens, inactivity, display presentation | Background protocol or GPS scheduling |

Allowed dependencies: all layers may depend on core; MeshCore and services may use hardware public APIs; services may use MeshCore public APIs; UI may use hardware, services and MeshCore public APIs. Lower layers never depend on UI. Cross-layer notifications use the common EventBus.

## Entry point

The main file contains only layer initialization and loop calls. Each layer manages its own internal components and tasks. Current entry point:

```cpp
#include "core.h"
#include "hardware.h"
#include "meshcore.h"
#include "services.h"
#include "watch_ui.h"

extern "C" void app_main(){
    core::init();
    hardware::init();
    meshcore::init();
    services::init();
    watch_ui::init();

    while(true){
        hardware::loop();
        meshcore::loop();
        services::loop();
        watch_ui::loop();
        core::loop();
    }
}
```

Initialization order is agreed. Core dispatches last and owns the idle wait through Scheduler. The existing Main entry point is unchanged; driver-specific deadlines and worker handoff are refined during integration. Error handling belongs inside the layers and shared startup mechanism, not in application-specific branches in main.

## Hardware

Each physical peripheral has its own ESP-IDF component with source, public headers and CMakeLists.txt. `hardware/hardware` initializes only essential infrastructure and processes Main-owned work. Optional peripherals are initialized and shut down by their designated consuming component. Shared buses and pins belong to `board`. NVS replaces the old Storage component name (`NVS.cpp`, `NVS.h`, `hardware::nvs`); SD remains a distinct filesystem and card-power component.

| Component | Responsibility | Main-task polling proposal |
|---|---|---|
| System | ESP32 system primitives | No |
| NVS | Internal flash key/value storage | No |
| board | Shared buses and pin definitions | No |
| AXP2101 | PMU, charging, battery and PMU IRQ | Yes |
| XL9555 | GPIO expander | No |
| Buttons | BOOT debounce and POWER event abstraction | Yes |
| PCF85063A | RTC | No |
| SD | SD filesystem and power control | No |
| SX1262 | LoRa hardware | MeshCore task owns radio processing |
| Bluetooth | BLE transport | ESP-IDF tasks; MeshCore consumes companion data |
| MIA_M10Q | GPS UART and receiver state | GPS task, not main task |
| BHI260AP | Motion, steps, gestures | Yes |
| DRV2605 | Haptic playback | Yes |
| CST9217 | Touch IRQ and samples | Yes |
| CO5300 | AMOLED commands, DMA and pixel transfers | No |
| NFC | Future NFC peripheral | TBD |

Proposed main hardware loop calls AXP2101, Buttons, BHI260AP, CST9217 and DRV2605 processing. GPS polling is deliberately excluded because the later agreed task model assigns it to the GPS task. PMU IRQ ownership must be singular; Buttons consumes decoded POWER events rather than independently clearing PMU status. Hardware loops are bounded, event-driven and UI-independent. Application-level GPS scheduling and screen timeout decisions do not belong in hardware.

## Startup

Layer order: Core → Hardware → MeshCore → Services → WatchUI → runtime.

The only unconditional hardware initialization calls are System, NVS, board, AXP2101, XL9555. The agreed prerequisite development order was SX1262, SD, PCF85063A, Bluetooth, MIA_M10Q and TimeService, followed by MeshCore integration. This is a delivery priority, not a boot order. All other peripherals are on demand. Buttons, motion, haptics, touch, display, NFC and audio remain deferred until headless MeshCore works.

Dedicated tasks are created by their owning layers and wait at a core-managed startup barrier (static FreeRTOS EventGroup in `core/Startup`). Release only when initialization has completed and critical dependencies are ready. Failed optional components remain disabled and do not enter their normal loops. Subscriptions may be registered during startup; current-state getters must be available so consumers need not rely on early events. Task-owned initialization must not deadlock waiting on the same barrier; worker-specific readiness handshakes remain to be designed when tasks are introduced. Core releases the persistent ready bit on the first `core::loop()` after all layer init calls return. Until then, layer loops must be safe before release (currently empty; future coordinators must skip normal work while `startup::is_ready()` is false). Critical init failures must not return normally; optional failures disable their feature. See [STARTUP.md](STARTUP.md).

Critical failures: core/EventBus, System power configuration, board, NVS, AXP2101, XL9555. Stop normal startup safely. Optional failures: SD (disable dependent storage functions), radio (disable radio communication), BLE (disable companion), RTC (alternative time sources), GPS, motion, haptics, touch, display or NFC (disable affected capability). A missing display must not stop background operation. Exact failure/recovery behavior will be validated per component.

## Execution and ownership

Four application tasks are the target architecture; ESP-IDF internal tasks are separate. The headless milestone introduces MeshCore alongside Main; MIA_M10Q already uses an on-demand receiver worker, and WatchUI remains deferred. Do not create placeholder tasks.

| Task | Ownership |
|---|---|
| Main (`app_main`) | Layer loops, hardware polling except task-owned devices, EventBus dispatch, background services, system power coordination |
| MeshCore | Protocol state, LoRa operations, companion protocol |
| GPS | Receiver runtime access, UART, acquisition timing and retries |
| WatchUI | All LVGL operations, rendering, UI state, input interpretation and display policy |

No manual CPU pinning for application tasks as a general policy. The existing on-demand GPS worker is the documented narrow UART interrupt allocation/free exception (D028). Use unpinned task creation for MeshCore and configure the ESP-IDF main task affinity appropriately where supported. Priorities, stacks and exact scheduling are open. Dedicated tasks block on events/deadlines rather than spin. Layer loops must not duplicate task-owned work. Cross-task commands use thread-safe public interfaces or owner queues; shared SPI and I2C access is synchronized. No LVGL calls from another task or ISR. Hardware ISR work is limited to safe notification/capture.

## Data ownership and pull-based state access

**Data is pulled; discrete occurrences requiring asynchronous notification are published.** Each component owns its current state and exposes public, thread-safe getters or coherent snapshots. Consumers choose when to read them. Cached getters must not initiate fresh peripheral bus transactions; the owner determines acquisition cadence, validity and freshness. Return snapshots by value rather than exposing mutable internal storage. Do not duplicate authoritative state across consumers. A UI may cache its last rendered values to avoid unnecessary redraws.

Examples of pulled data: battery percentage and voltage, charging status, GPS position and satellite count, time, heading and Bluetooth connection status. Examples of discrete notifications: button press/release, charger connection/disconnection when a reaction is required, wrist gesture, incoming MeshCore message and pairing request. Touch movement and GPS fix transitions are evaluated when their consumers are implemented. A transition event is justified only by a real notification requirement; it is not a substitute for querying current state. Commands continue to use public APIs and owner-task handoff where needed.

For example, the future AXP2101 component may expose `get_battery_state()` returning a coherent snapshot of percentage, voltage, charging and charger presence. The exact fields, freshness and synchronization mechanism will be agreed during hardware integration. WatchUI pulls the snapshot when needed, including on wake, without requiring battery change events.

`BatteryChanged` has been removed from both event definitions and the central variant by the user; verified in GitHub. No EventBus engine changes are required for this policy. Introduce event types only when actual producers and consumers need them.

## Shared EventBus

One bus for every component and layer. Suggested component layout: `core/EventBus/include/EventBus.h`, `Events.h`, and grouped `events/HardwareEvents.h`, `MeshCoreEvents.h`, `ServiceEvents.h`, `UIEvents.h`, `SystemEvents.h`. Event definitions are centrally accessible, strongly typed and free of layer-specific implementation dependencies.

Conceptual API: `events::init()`, `events::loop()`, `events::publish(payload)`, `events::subscribe<Event>(handler)`, `events::unsubscribe(...)`. See EVENTBUS.md for the implemented API. Example: `events::publish(ButtonPressed{ButtonId::boot});`.

- Asynchronous, thread-safe delivery; multiple subscribers see the same event.
- Fixed-size queues, no heap allocation during normal event processing; explicit overflow reporting and recovery.
- FIFO ordering for accepted events within the defined queue semantics. No silent loss of critical transitions.
- Main task dispatches events; subscriber work is bounded and nonblocking. Hand off UI/MeshCore/GPS work to the owning task rather than executing it in the dispatcher.
- High-rate touch moves may be coalesced or buffered, preserving press/release ordering and recovery. Initial capacity is 64 events, with 32 subscriptions and a maximum of 16 dispatches per pass; producer-specific recovery remains open.
- Events report discrete occurrences requiring notification. Routine state changes are not broadcast. Commands and current-state queries use public APIs and thread-safe snapshots.
- One publisher/owner per event definition. No raw transient pointers in asynchronous payloads. Large data ownership and lifetime rules to be defined before use.

## Power and UI

System configures 80–160 MHz dynamic CPU frequency scaling and automatic light sleep during hardware initialization, before other hardware components. ESP-IDF tickless idle and USB Serial/JTAG connection protection are required. No manual sleep calls, artificial wake mechanism, fixed polling, or power measurements are required. Each peripheral must establish its natural wake sources and acquire/release necessary PM locks as it is integrated; a normal interrupt alone is not sufficient to wake from light sleep. USB host connection prevents automatic light sleep during development. Actual disconnected sleep/wake remains to be verified with real peripherals. Keep GPS/BLE/radio and display activity guards consistent with actual resource ownership. The PowerManagement service is deferred until application policy is needed. The UI controls display inactivity and navigation; hardware controls panel commands. Preserve validated hidden redraw before revealing the panel when UI is implemented. No EEZ Flow engine, native Flow variable bridge or Flow runtime dependency. Designer and generated code stay separate from handwritten C++; do not manually edit generated code.

## Implementation status — EventBus 2.1

See [EVENTBUS.md](EVENTBUS.md) for the initial implementation contract and verification notes. The existing Main loop order remains unchanged; Core dispatches last and uses Scheduler. Startup release, periodic deadlines and POWER-key event delivery have been verified; worker synchronization and disconnected sleep remain pending. Owner-task handoff remains future component work.

## Main-task scheduler — milestone 2.3

`core/Scheduler` owns a static FreeRTOS binary semaphore. Core initializes it before EventBus. Accepted publications signal it outside the queue lock. The signal is retained until Main consumes it, so a publication between the queue check and wait cannot strand accepted work. Main waits for the earliest absolute monotonic deadline submitted during the current pass, or an explicit wake; without either, it blocks indefinitely. Main-owned components retain their own deadlines and resubmit them on every pass using `scheduler::request_deadline()`. There is no fixed polling fallback. Pending events or already due deadlines retain a one-tick fairness delay. Wake requests are coalesced, not counted; the queue remains the source of truth. No new application task or ISR publication API is introduced. Scheduler also supports ISR wake notification through wake_from_isr(), not ISR event publication. Worker tasks signal Main through `scheduler::wake()` after updating synchronized state; they do not submit Main deadlines. Driver timing, hardware IRQ wakeup, worker mailboxes and light-sleep behavior remain integration work. See [SCHEDULER.md](SCHEDULER.md).

## NVS — milestone 3.2

`hardware/NVS` initializes the default NVS namespace partition (64 KiB in the custom table) after System. It owns the ESP-IDF NVS adapter, not settings schemas, defaults or application policy. Critical initialization failure aborts; no automatic partition erase. Callers own handles, check errors, commit mutations explicitly and close handles. No polling, deadlines, events, wake sources or permanent sleep locks. See [NVS.md](NVS.md).

## Board — milestone 3.3

`hardware/board` owns physical ESP32-S3 pin assignments, XL9555 board wiring indices, I2C0 and SPI2 initialization, and shared SPI operation exclusion. Drivers own their I2C addresses, device registration and individual transactions. Display QSPI remains dedicated to CO5300. SPI manual CS lines for LoRa/NFC are initially high; SD CS stays released with pull-up for SDSPI. No global I2C mutex is added; use ESP-IDF transaction synchronization and protect driver-specific multi-operation sequences if needed. Board installs the shared non-IRAM GPIO ISR service once during initialization. Drivers register and remove only their own handlers and configure their own wake sources. Never uninstall the shared service during normal operation. Board adds no wake source, polling, task or persistent PM lock. See [BOARD.md](BOARD.md).

The active custom partition table has 64 KiB NVS, 4 KiB PHY, 15.75 MiB factory app and 128 KiB coredump; no OTA. Target boot confirms 8 MiB quad PSRAM at 80 MHz and successful memory test. Coredump functionality is not yet verified.

## AXP2101 integration — milestone 3.4

See [AXP2101.md](AXP2101.md). AXP2101 owns PMU registers, peripheral rail control, battery snapshots and IRQ acknowledgement. Main polls only due battery samples and asserted/retry IRQs. GPIO7 is a natural active-low sleep wake source. Scheduler provides non-IRAM ISR wake support. Hardware loop guards Startup readiness. Buttons will consume PowerKeyShortPressed; no synthetic press/release pair. Charger notifications are observed state transitions; cached getters remain authoritative. Other IRQ enable bits are masked; charger settings and CPU supply preserved. Target startup, battery snapshots, rail readback, periodic deadlines and short POWER-key event verified; charger transitions, rail switching and disconnected sleep remain pending.

## XL9555 — milestone 3.5

The expander exposes only named board functions: haptic enable, display enable, touch reset, LoRa antenna selection and SD detect. Raw GPIO/register operations are private. Startup disables haptic and display outputs and configures SD detect as input; all other pins are preserved. A static device mutex protects compound operations; no loop, events, task or wake source. SD detection is an on-demand physical read, not a cached getter. See [XL9555.md](XL9555.md).

## Headless MeshCore milestone

The first major deliverable is a working radio/companion device without watch UI. SX1262 uses Board SPI2, AXP2101 radio power and XL9555 antenna selection; SD shares SPI2; PCF85063A uses I2C0; Bluetooth supplies companion connectivity. NVS and SD provide persistence according to the future MeshCore storage design. MeshCore owns protocol state and radio runtime in its unpinned task. Exact radio IRQ handoff, BLE pairing, storage and clock interfaces remain to be agreed. Existing layer ownership and failure policy are preserved. See [ROADMAP.md](ROADMAP.md) for the delivery sequence.

## On-demand peripheral lifecycle (agreed)

The hardware layer provides functionality; the consuming component controls its lifecycle. The driver owns power, bus registration, interrupts, wake sources and hardware cleanup. The consumer calls error-returning init and shutdown, and handles optional failures. Unused peripherals remain inactive; failed initialization rolls back acquired resources, with cleanup errors reported. Reinitialization is supported after successful shutdown. Multiple consumers must agree on one lifecycle owner before sharing a device. Do not introduce a generic resource manager prematurely.

SX1262 belongs to the MeshCore task, including initialization and shutdown. Main owns it only in temporary verification. The driver exposes atomic availability/state and owner-only radio operations; no radio task, EventBus packet copies or radio mutex. DIO1 notifies the owner (or a supplied ISR-safe wake callback for verification); check the asserted level before sleeping and retain the TX deadline. See [SX1262.md](SX1262.md).

## Native MeshCore port — milestone 4.1 (D030)

The MeshCore layer now contains the ESP-IDF `meshcore/MeshCorePort` component. It compiles an explicit source list from the unmodified MeshCore and Monocypher Git submodules pinned at the approved revisions (see [MeshCorePort.md](MeshCorePort.md)). The portable protocol core is linked through the layer coordinator; no runtime engine instance or dedicated MeshCore task is introduced yet. No Arduino framework, RadioLib, companion implementation or additional peripheral activation is part of 4.1.

Native compatibility headers adapt AES-128, SHA-256 and HMAC to ESP-IDF PSA Crypto. Retain bundled upstream Ed25519 for key generation, signing and shared-secret calculation; use Monocypher for signature verification. Preserve protocol wire bytes and private-key representation. Minimal Stream compatibility is scoped to the port. Unexpected backend failures abort rather than returning invalid crypto output; production recovery and secure entropy policy remain open.

Fix1 marks the upstream public header path SYSTEM PUBLIC and keeps the C++ reorder-warning exception local to MeshCorePort. Do not modify upstream headers or disable application warnings. The source-presence manual verification may depend on the port; the production hardware layer does not depend on MeshCore. The one-shot test passed 28/28 target checks, including independent known-answer vectors, packet serialization and pool scheduling. This verifies the tested primitives, not full protocol execution or network interoperability. See [MeshCorePort.md](MeshCorePort.md) and [ROADMAP.md](ROADMAP.md) for results, limits and the staged 4.2–4.8 plan.
