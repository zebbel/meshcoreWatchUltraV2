# Firmware architecture

[Manual home](README.md)

[Tasks](TASKS.md) · [Entry point](../main/main.cpp)

## Layer structure

The firmware uses explicit ESP-IDF components. Main is a layer coordinator; hardware contains no MeshCore protocol logic. Services coordinate application policy using lower-layer APIs. WatchUI owns rendering and user application execution. No alternative entry point, hidden checker or Arduino runtime.

```mermaid
flowchart TD
A["app_main"]
A --> C["Core"]
A --> H["Hardware"]
A --> M["MeshCore"]
A --> S["Services"]
A --> W["WatchUI"]
C --> ST["Startup / Scheduler / EventBus"]
H --> B["Board / buses / drivers"]
M --> E["Native engine / storage / companion"]
S --> G["GPSService / TimeService / PowerService / USBStorageService / SleepDiagnosticsService"]
W --> U["LvglPort / EEZ / user application"]
```

| Layer | Responsibility | Reference |
| --- | --- | --- |
| Core | Persistent startup barrier, Main deadlines and typed event dispatch | [Core](core/README.md) |
| Hardware | Buses, device state, interrupts, resource ownership and driver cleanup | [Hardware](hardware/README.md) |
| MeshCore | Native owner task, RF, dataset, companion protocol, inbox and commands | [MeshCore](meshcore/README.md) |
| Services | Main-owned time, position and power policy; bounded callback bridge to MeshCore | [Services](services/README.md) |
| WatchUI | Owner task, explicit display controller, user EEZ screens and application, LVGL port and cached input bridge | [WatchUI](watch_ui/WatchUI.md) |

Normal dependencies point downward. Services supplies callback interfaces to MeshCore before Startup; callbacks do not synchronously call back into the owner. WatchUI sends status acknowledgments to PowerService through its public API. Hardware tasks and ISRs use Core wake mechanisms but never execute UI logic.

## Startup

```mermaid
flowchart TD
A["Bootloader and ESP-IDF"] --> B["app_main"]
B --> C["core init: Startup Scheduler EventBus"]
C --> D["hardware init: System NVS Board PMU expander display touch buttons motion"]
D --> E["meshcore init"]
E --> F["services init: Time GPS Power and platform callbacks"]
F --> G["watch_ui init"]
G --> H["First Main loop pass"]
H --> I["core loop releases persistent barrier"]
E -.-> M["MeshCore worker waits"]
G -.-> W["WatchUI worker waits"]
M --> J["Identity recovery / SD load / RF and BLE"]
W --> K["LVGL / EEZ init / application-requested first frame"]
I --> J
I --> K
I --> L["Event dispatch and Scheduler wait"]
```

The barrier is a persistent readiness condition, not merely an EventBus hint. Main never waits for a worker blocked on Startup. Optional peripherals can fail independently and report errors; a successful boot does not imply all hardware is ready.

## Data paths

```mermaid
sequenceDiagram
    participant U as WatchApplication / WatchUI
    participant M as MeshCore owner
    participant R as SX1262
    participant B as NimBLE host
    U->>M: Submit copied command (bounded queue)
    M-->>U: Acceptance / command ID
    M->>R: Native packet / CAD / TX
    R-->>M: IRQ and terminal result
    M->>M: Publish inbox / result snapshots
    U->>M: Read status and message copies
    B->>M: Authenticated session RX frame / wake
    M->>B: Bounded response queue
    B-->>M: Stack submission outcome
```

```mermaid
sequenceDiagram
    participant H as Hardware IRQ
    participant N as Main
    participant U as WatchUI
    participant L as LvglPort
    participant D as CO5300
    H->>N: ISR wake (no I/O)
    N->>N: Driver service / cache update
    N->>U: Changed input / VBUS / shutdown snapshots
    U->>L: LVGL service or full redraw
    L->>D: Packed RGB565_SWAPPED dirty bands or full frame
    D-->>L: Transfer completion / final drain
    U->>D: show after successful redraw
```

The screen-sized PSRAM draw buffer normally allows full page rendering before transfer and smaller dirty-band rendering for widget updates. The dedicated SPI3 QSPI requests 80 MHz; the driver copies into private internal DMA slots and waits for TE only before a visible complete synchronous frame. Automatic small-buffer fallback remains. See [LvglPort](watch_ui/LvglPort.md) and [CO5300](hardware/CO5300.md). No direct PSRAM DMA, new rendering task or periodic GUI tick.

## Power modes

Display sleep, ESP32 automatic light sleep and PMU power-off are independent. A Main-owned core observer, snapshot comparisons, sanitized BLE link hints and an owner-dispatched [UI event queue](watch_ui/Events.md) carry cached observations. Optional subscriptions filter delivery even while the panel sleeps; pointer reconciliation and PowerService coordination remain independent. The user application owns normal inactivity and display wake/sleep decisions. The owner uses a [fixed owner timer pool and work-triggered refresh](watch_ui/Timers.md). A requested display sleep stops LVGL and display-eligible timers (Always timers may still run) and sleeps the CO5300 while MeshCore remains available. Touch wake-only continues normal scanning; step sensing may retain ALDO4. The application keeps the Charging page awake only during actual charging; the framework does not impose that policy. Separate conservative PMU evidence flags protect automatic light sleep and shutdown even when the display may sleep. CPU DFS is 80–240 MHz; LvglPort holds a scoped CPU maximum lock through rendering and final DMA drain. Actual residency depends on locks and runnable work. See [System](hardware/System.md).

USB storage is mutually exclusive with graceful shutdown. Main coordinates a reversible MeshCore suspension and exclusive raw SD access. The USB PHY is routed between native Serial/JTAG and OTG without rebooting; the watch UI and independent hardware services remain active. See [USBStorageService](services/USBStorageService.md).

Graceful shutdown is battery-only, confirmed by a user action, and coordinated by Main. MeshCore drains accepted work and saves dirty state, then releases RF/BLE; the coordinator suspends GPS, UI, touch and motion, checks rails/power and requests PMU off. A failure initiates recovery rather than forced sleep/reboot. Independent 10 s POWER cutoff does not require firmware cooperation and can lose unsaved state. See [PowerService](services/PowerService.md).

## Storage and memory

Identity and device preferences live in NVS, authoritative node dataset on SD, message history in RAM. MeshCore runtime and eligible LVGL allocations use PSRAM; DMA, ISR/critical memory and task stacks retain required internal RAM. Native immutable assets and Klio firmware stay in flash. See [Storage](meshcore/Storage.md), [LvglPort](watch_ui/LvglPort.md) for memory and storage contracts.

## Application boundary

[Screen management](watch_ui/Screens.md) separates logical selection from LVGL completion, integrates both navigation paths, and enables screen-owned timer/event routing only when eligible; it stays inside the same WatchUI task. [Input](watch_ui/Input.md) extends the owner with synchronous raw/gesture arbitration before native LVGL pointer processing, a separate per-contact capture decision, independently requested hardware sources, and verified held-wake forwarding. Main derives BOOT timing from debounced snapshots via its scheduler; no change to the PMU classification or shutdown interlock. Input callbacks share the existing 16-callback budget with optional queued events. Gesture deadlines are on demand; no additional task or compulsory tick. Wrist detection uses the cached motion sensor observations and both FIFO IRQ paths.

The three application hooks live in `WatchApplication.h`; optional `input::Activity` and `display::TransitionHandler` observers provide application-controlled policy. No hardwired framework policy or mandatory tick. User-owned `application/include/WatchSettings.h` exposes application settings; defaults come from `WatchSettingsFields.inc`, with validation and deferred application in `WatchSettings.cpp`. See [application flow](watch_ui/ApplicationFlow.md) for the current app. All normal UI behavior belongs in the user application; framework mechanisms preserve reliable state reconciliation without another task or mandatory polling.

Optional [sleep diagnostics](services/SleepDiagnosticsService.md) measure sleep-call durations only within confirmed display-asleep and battery-only windows. They register callbacks only when requested.
