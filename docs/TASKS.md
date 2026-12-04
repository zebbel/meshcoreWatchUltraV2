# Task architecture and shared resources

[Architecture](ARCHITECTURE.md) · [Hardware reference](hardware/README.md)

## Running tasks

| Task | Entry / source | Priority | Stack bytes | CPU affinity | Lifetime |
| --- | --- | --- | ---: | --- | --- |
| Main | [app_main](../main/main.cpp) | ESP-IDF main priority | 3,584 configured | Unpinned (boot log CPU0 is not a permanent pin) | Permanent |
| MeshCore | [worker_main](../meshcore/meshcore/MeshCoreTask.cpp) | 5 | 16,384 static internal | Unpinned | Permanent |
| WatchUI | [task](../watch_ui/watch_ui/watch_ui.cpp) | 4 | 16,384 internal | Unpinned | Permanent |
| GPS | [worker_main](../hardware/MIA_M10Q/MIA_M10Q.cpp) | 4 | 5,120 | CPU1 | On demand |
| nimble_host | [Bluetooth.cpp](../hardware/Bluetooth/Bluetooth.cpp) | `configMAX_PRIORITIES-4` | 6,144 (explicit creation) | Unpinned | While BLE active |

The table is based on explicit task creation and [sdkconfig](../sdkconfig), not a live FreeRTOS task dump. ESP-IDF additionally runs idle tasks (one per core), timer/SDK and Bluetooth controller work; controller configured CPU0, esp_timer task CPU0 with configured 3584-byte stack. SDK internal task set/lifetime depends on enabled components. The project does not add a separate task for every driver, EventBus, Scheduler, TimeService, GPSService, PowerService or LvglPort. No complete runtime census or timing/worst-case execution measurement is claimed.

## Ownership diagram

```mermaid
flowchart LR
    subgraph Main["Main task"]
        HW["Hardware IRQ processing and cached status"]
        S["TimeService / GPSService / PowerService"]
        E["EventBus dispatch / Scheduler wait"]
    end
    subgraph MC["MeshCore task"]
        C["Command queue / native engine"]
        D["Storage / companion protocol"]
    end
    subgraph UI["WatchUI task"]
        A["User application / EEZ"]
        L["LVGL / display owner"]
    end
    G["GPS worker CPU1"]
    B["nimble_host"]
    HW -->|Changed input snapshots| A
    S -->|Shutdown transaction| A
    A -->|UI acknowledgement| S
    A -->|Copied commands / read getters| C
    C -->|Results and snapshots| A
    C -->|Events and wake| E
    S -->|Freeze / cancel| C
    C -->|Power status / preferences| S
    S -->|Named GPS request / release| G
    G -->|Cached UTC / PVT and wake| S
    D -->|Transport queues| B
    B -->|Notify / coherent link status| D
    HW --> I["I2C0 PMU / touch / motion / expander"]
    S --> T["I2C0 RTC"]
    G --> U["UART1 GNSS / PMU rail"]
    C --> R["SPI2 SX1262"]
    D --> V["SPI2 SD"]
    L --> Q["SPI3 CO5300 / gate"]
```

The arrows show actual logical relationships, not permission for direct access to every component. Cross-task requests use queues/mailboxes, value copies, synchronized state or notifications. The SPI and I2C resources are shared even when drivers have different owners.

## Main task

```mermaid
flowchart TD
A["hardware loop"] --> B["meshcore loop: currently empty"]
B --> C["services loop: bridge TimeService GPS policy GPSService PowerService"]
C --> D["watch_ui loop: snapshot bridge / BOOT hold deadline"]
D --> E["core loop"]
E --> F{"Startup released?"}
F -->|No| G["Release barrier"]
F -->|Yes| H["Dispatch EventBus up to 16"]
G --> H
H --> I["Scheduler wait"]
I -->|Wake or earliest deadline| A
```

Hardware `loop()` runs PMU, buttons, touch and motion, then updates the USB sleep guard. Services performs time bridge before/after TimeService, forwards changed persisted GPS policy, processes GPSService then PowerService. WatchUI loop compares cached input and power state, derives BOOT classification from debounced observations and registers an on-demand Main deadline, no LVGL or panel I/O. Core dispatches events; Scheduler takes binary semaphore until work or earliest absolute deadline. Main must not block waiting on a task that needs its own loop to progress.

## MeshCore owner

```mermaid
flowchart TD
A["Wait Startup / initialize once"] --> B["Process up to four queued commands"]
B --> C["Service native dispatcher / RF"]
C --> D["Service companion / lifecycle"]
D --> E["Publish state / results / inbox"]
E --> F["Due safe SD flush"]
F --> G["Compute next RF / engine / BLE / SD / power deadline"]
G --> H{"Work pending?"}
H -->|Yes| Y["Yield as needed"]
H -->|No| W["Task notification wait"]
Y --> B
W --> B
```

Single authoritative runtime in PSRAM, protected snapshots and bounded 16-entry FIFO. No hardware I/O or callbacks while holding state mutex. Up to 32 correlated results; pending cannot be evicted. Native engine services packet/ACK deadlines; shutdown admission freeze differs from actual quiescence. [MeshCore architecture](meshcore/Architecture.md), [MeshCore API](meshcore/ApplicationAPI.md).

## WatchUI owner

```mermaid
flowchart TD
A[Startup / init LVGL and EEZ] --> B[Application init / request target]
B --> C[Consume cached reports and requests]
C --> D{Shutdown hold?}
D -->|Yes| E[Force suspend / acknowledge]
D -->|No| F[Reconcile raw input / pre-LVGL arbitration]
F --> O[Dispatch subscribed events within shared budget]
O --> G[Optional activity observer / application requests]
G --> H[Apply deferred navigation / display requests]
H --> X[Dispatch eligible timers / apply requests]
X --> I{Awake?}
I -->|Yes| J[Work-triggered EEZ refresh / LVGL service]
I -->|No| K[No LVGL / Always timers may run]
J --> L[Apply callback requests / compute earliest deadline]
K --> L
L --> M[Wait for deadline or notification]
M --> C
E --> N[Wait for recovery notification]
N --> C
```

Owner-only EEZ/LVGL/panel, with user-owned application code under `watch_ui/application/`. Stage 8.1 supplies explicit display requests and status; normal startup/wake/sleep/USB/inactivity decisions are in the application policy. Stage 8.3 removes the mandatory 100 ms awake tick and old policy deadline. A 32-slot framework-owned, application-configured timer pool shares the scheduler with LVGL deadlines and 33 ms held-pointer reads. No separate task; generated refresh follows work. The initial application owns a 5 s one-shot inactivity timer. Always timers may run asleep. Touch FIFO 16 reports, overflow cancels/resynchronizes gesture. The default application handles BOOT/POWER/wrist/touch/charger wake and POWER confirmation hint without choosing new screens. System shutdown still overrides normal policy. Stage 8.2 installs a single Main-owned EventBus observer, a separate 64-record UI FIFO, nine latest-value slots and a 16-callback per-pass budget. Subscribed global callbacks run on WatchUI even while asleep; optional unsubscriptions do not disable mandatory pointer/safety processing. Stage 8.4 adds screen lifecycle, screen timer ownership and screen-specific routing in this same task; serialized EEZ fades and their bounded completion deadline join the scheduler. Stage 8.5 handles up to two retained touch reports per pass with pre-LVGL global/screen arbitration, shared 16-callback input/queue budget, cancellation and one-shot gesture deadlines. Stage 8.6 exposes optional `input::Activity` and applied display transition observers; the framework no longer calls a private application policy function. Activity reconciliation precedes timers and is independent of queued hints. No new task or periodic tick. Stage 8.7 changes no runtime scheduling. [Regression](watch_ui/Regression.md). [Input](watch_ui/Input.md). [Screens](watch_ui/Screens.md). [Timers](watch_ui/Timers.md). [WatchUI](watch_ui/WatchUI.md), [Stage 8 specification](WATCH_UI_STAGE8.md).

## GPS and Bluetooth workers

GPS starts on first named request and stops on last successful release; CPU1 affinity keeps UART IRQ setup/teardown consistent. UART work owns a no-light-sleep guard. TimeService and GPSService keep independent requests. NimBLE host services stack callbacks and bounded transport queues, not MeshCore protocol operations. Wake callbacks only notify; do not re-enter Bluetooth APIs. See [GNSS](hardware/MIA_M10Q.md) and [Bluetooth](hardware/Bluetooth.md).

## Communication contracts

| Producer → consumer | Mechanism | Main rule |
| --- | --- | --- |
| ISR → Main | `scheduler::wake_from_isr()` | Signal only, no I2C/log/allocation/EventBus |
| SX1262 IRQ → MeshCore | Owner notification / ISR-safe callback | Owner checks pending level before wait |
| Main → WatchUI | Snapshot bridge, bounded FIFO, task notification | Do not render from Main |
| WatchUI → MeshCore | Command queue, value-copy getters | Acceptance != execution != RF receipt |
| MeshCore → Main | EventBus + Scheduler wake / status copies | Main dispatches, hints may drop |
| Main / UI owner → WatchUI | [UI event bridge](watch_ui/Events.md) | Optional subscriptions, bounded FIFO/status slots; callbacks on WatchUI only |
| Main → MeshCore | Shutdown begin/cancel, platform completion | Worker drains/restores; no direct RF I/O in Main |
| Main ↔ GPS | Named request/release, cached snapshot, Scheduler wake | Last release bounded; no callback wait cycles |
| NimBLE ↔ MeshCore | Frame queues, coherent generations, notification | Never replay into changed session |
| WatchUI ↔ PowerService | Transaction-tagged cached request/acknowledgment | Main verifies actual subsystem status |

## Where tasks interfere

| Shared resource | Contenders | Coordination / consequence |
| --- | --- | --- |
| I2C0 | Main drivers, RTC, RF/SD/GPS PMU operations, panel gate | SDK master plus driver-local mutexes; compound operations serialized; long transfer may delay other requests |
| SPI2 | MeshCore radio and SD consumers | Board gate before SDK bus lock; SD session excludes radio SPI; never access other SPI or wait across session |
| SPI3 | WatchUI panel only | Synchronous DMA drain; no shared SPI2 lock |
| UART1 | GPS worker | Dedicated worker and named ownership; retain active sleep guard |
| NVS / flash | Identity, BLE bonds, PMU marker | Owner namespaces and SDK operations; no erase or unauthorized mutation |
| MeshCore state | MeshCore, Main and UI getters | Bounded mutex-protected copies; no I/O/callbacks under lock |
| EventBus | Task producers; Main registry/dispatch | 64 events, 32 subscriptions, 16 dispatches/pass; overflow is observable |
| WatchUI events | Main observer and owner producers; WatchUI dispatch | 64 FIFO + 9 status slots, 16 callbacks/pass, overflow/reconciliation diagnostics |
| LVGL | WatchUI only | All access on owner task; no Main/ISR render |
| Internal RAM / PSRAM | All tasks | Internal stacks/required DMA/critical allocations; PSRAM for eligible bulk data; check allocation results |
| CPU / power locks | All tasks and SDK | Priorities, no arbitrary core pinning, bounded budgets, PM locks; light sleep only when permitted |

SD lock order: SD mutex → PM guard → Board gate → SDK bus. Release in reverse. No cross-task wait while holding shared-resource or snapshot locks. Higher-priority work can preempt other work; no hard real-time latency guarantees. The current scheduler relies on monotonic deadlines rather than wall clock. For actual power residency use diagnostics; no automatic continuous profiler.


Stage 8.6: the owner delivers the optional reconciled activity callback on the same existing passes (before timer dispatch), and optional applied display-transition observer outside locks, including forced transition status. Registration adds no task, queue or periodic deadline. App settings changes request one existing owner notification; no direct private notifier call from the application. No normal callbacks during held shutdown except the applied-transition observer, which cannot defeat the interlock. Stage 9 will investigate measured CPU wake frequency/residency.
