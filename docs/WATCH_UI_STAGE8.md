# WatchUI framework redesign — Stage 8 living specification

**Repository:** `zebbel/meshcoreWatchUltraV2`  
**Branch:** `main`  
**Approved starting baseline:** `5d0255e00a7b9d6c8757d06f72d6718f527d2539` (`fixed display sleep`)  
**Repository location for this document:** `docs/WATCH_UI_STAGE8.md`  
**Last updated:** 2026-12-04  
**Status:** 8.1–8.6 user-published; 8.6 native startup and ordinary functional operation accepted by the user; 8.7 documentation/cleanup and host regression delivered; local deletion/rebuild and user publication pending; 8.8 reference application and Stage 9 planned
**Release / GitHub publication:** Not authorized

This file is the persistent development handover for the WatchUI redesign. It records the agreed architecture, functional requirements, decisions, open engineering questions, implementation order and acceptance evidence. It must remain current after each successful development increment. Sections describing the approved final architecture remain requirements unless the increment log and current reference explicitly record implementation.

## 1. Instructions for resuming development in a new chat

1. Read this file from the latest user-published GitHub checkout. Read the progress table, change log and open decisions before modifying anything. Verify the actual current branch and commit; the starting baseline above is historical once later increments are published.
2. Compare the next increment against the actual source and current documentation. Do not infer completion from a proposal, a generated archive, or the absence of an error report.
3. Implement only the agreed increment. If a new material architectural, functional, memory, power, performance or dependency decision is needed, present choices with their consequences and a recommendation, and obtain the user's decision before implementing it.
4. Preserve working firmware behavior, public component contracts, SDK configuration, pinned third-party sources and user-owned EEZ/application work. Use relevant external regression tests; do not retain temporary test harnesses or conditional verification modes in production firmware.
5. Deliver a ZIP containing complete new and modified source files, including this updated Markdown file and any affected reference documentation, with paths relative to the repository root. **Do not deliver Git patches.** State any necessary manual migration steps or deletions explicitly. Do not overwrite unrelated user work.
6. Report completed changes, exact baseline, tests actually run and their results, remaining risks, and outstanding acceptance checks. Record separately whether an increment is implemented, host-tested, accepted on the target, and published by the user. Never mark deferred tests as passed.
7. The user builds, flashes, tests and publishes locally. Never commit, push, merge, open a pull request or publish a GitHub release without explicit authorization. Increment the application version when preparing an authorized release.
8. Update this document with each successful step, including the implementation details, test evidence, public interface changes, new approved decisions, and the next step. Include the complete updated file in each delivery. If the user confirms a target result or publication, record that evidence at the next document update (or deliver an updated Markdown file if requested).

The initial seven increments are a development sequence, not authorization to skip unresolved design choices or to publish changes. Stage 8 application work should build on the completed framework rather than modifying its internals for ordinary UI behavior.

## 2. Objective and design principle

The user wants a **display framework, not a predefined watch application**. The framework handles technical complexity; the application owns normal behavior. The user designs screens in EEZ Studio, exports generated LVGL source, implements one C++ screen class per screen, and controls the entire watch experience without changing the framework.

**The framework provides mechanisms. The application defines policies.**

The application decides when the display sleeps or wakes, which sources are enabled, which incoming events wake the display, which screen is selected on wake, how buttons and gestures behave, what notifications do, and how settings are stored. No ordinary application policy is hardcoded in the framework. Essential hardware safety, exclusive LVGL access, input consistency and coordinated system shutdown remain framework/system responsibilities.

## 3. Starting point and preserved functionality

The approved starting commit includes the Stage 7 display-sleep correction. The user confirmed that display sleep works again. The corrected AXP2101 interface separates normal `charger_connected` detection from conservative `external_power_possible` protection. Preserve that separation, the PMU shutdown interlocks, and the 80–160 MHz automatic light-sleep policy. Physical shutdown and actual sleep current/residency were not verified; earlier physical tests were deferred by the user.

At the starting baseline:

- `main/main.cpp` calls each layer's initialization and loop. Main owns hardware/service coordination and the EventBus dispatcher.
- `watch_ui/watch_ui/watch_ui.cpp` owns the existing WatchUI task, display transitions, LVGL scheduling, touch bridge, inactivity/wake policy and shutdown coordination.
- WatchUI is an unpinned task, priority 4, with a 16,384-byte stack. It waits for the Startup barrier. The application callbacks and all LVGL access use this same task.
- `WatchApplication.cpp` contains empty user hooks `application::init()` and `application::tick()`. The infrastructure currently invokes the application tick immediately on wake and every 100 ms while awake.
- EEZ's generated `ui_init()` creates screens and selects Main. Generated `ui_tick()` calls `tick_screen(currentScreen)`. Generated `loadScreen()` updates EEZ's own current-screen index and requests a 200 ms fade. Preserve generated code and its internal screen bookkeeping.
- The current export has Main, Charging and Pairing screens. Do not assume that future screens already exist.
- CO5300 and LvglPort have existing blank-wake, complete-frame render, show, suspend and sleep ordering; retain those guarantees and single-owner access.
- Existing touch handling suppresses a waking contact until release, cancels incomplete gestures on overflow, and reconciles the actual touch snapshot. Preserve safe handling rather than inventing input edges.
- Existing PowerService can suspend the UI during confirmed shutdown, and requires transaction-correlated acknowledgements. Retain recovery and safety behavior independently of application policy.
- MeshCore, Bluetooth, SD/NVS, GPS, TimeService, hardware drivers, scheduler, EventBus and system power management are not being redesigned. Keep existing public functionality, upstream MeshCore and other third-party pins, LVGL 9.5.0, ESP-IDF 6.1.1 and user-maintained EEZ source intact. Narrow integration changes may be necessary to expose the agreed events; do not change unrelated behavior.

Reference current repository documentation, especially `docs/ARCHITECTURE.md`, `docs/TASKS.md`, `docs/watch_ui/WatchUI.md`, `docs/watch_ui/LvglPort.md`, `docs/watch_ui/EEZ.md`, `docs/watch_ui/ApplicationDevelopment.md`, `docs/core/EventBus.md`, `docs/hardware/AXP2101.md`, `docs/services/PowerService.md` and the component headers. This file is the requirements/progress record; existing implementation reference documents remain descriptions of the actual implemented code and must be updated as changes land.

## 4. Architecture

```mermaid
flowchart TD
    subgraph APP[User-owned application]
        AC[Application controller]
        DP[Display policy]
        AS[Application settings]
        SC[Individual screen classes]
        AC --- DP
        AC --- AS
        AC --- SC
    end
    subgraph FW[WatchUI framework - existing owner task]
        ED[Event dispatcher]
        TM[Timer manager]
        SM[Screen lifecycle manager]
        DC[Display controller]
        IM[Input and gesture manager]
    end
    APP <--> FW
    FW <--> LV[LVGL and EEZ]
    FW <--> HW[Hardware and service APIs]
    HW --> EB[Main / bounded event bridge]
    EB --> ED
    PS[PowerService] --> DC
```

### 4.1 Execution and ownership (approved 2A)

- One existing WatchUI task runs application callbacks, screen callbacks, EEZ actions, navigation, timers, gesture handling and LVGL. No second application or rendering task, no extra task stack, and no LVGL mutex requirement for application callbacks.
- All LVGL and owner-only panel operations execute in WatchUI. Main continues to own its hardware/service work and EventBus subscriptions/dispatch. Other producers communicate through the existing safe interfaces and a bounded bridge.
- Application callbacks must be bounded and nonblocking. Use component mailboxes and cached snapshots, not synchronous cross-owner waits, hardware I/O from the wrong owner or rendering in Main callbacks.
- The WatchUI task may receive subscribed events and eligible application timer expirations while the display sleeps. It waits until work or a deadline; it must not continuously execute because the display is off. Waking the CPU to process an event does not imply waking the display.
- Remove the mandatory 100 ms application tick in the completed redesign. Continue to service LVGL and generated EEZ updates as needed when rendering is active; the actual scheduling contract for `ui_tick()` is an implementation detail to settle without altering generated sources or adding unnecessary polling.

### 4.2 Ownership boundary

| Application owns | Framework owns |
|---|---|
| Startup screen and display power decision | Task startup and safe display transitions |
| Wake-source policy, normal sleep decisions | Input acquisition bridge and configurable source control |
| Inactivity timeout, USB behavior | Timer scheduler and transition status |
| Navigation, screen-specific logic | Screen registration and lifecycle coordination |
| Button and gesture actions | Event delivery and gesture recognition |
| Notification and pairing behavior | LVGL rendering/input integration |
| Settings schema, persistence and defaults | Reliable bounded delivery and error diagnostics |
| Confirming a shutdown action | PowerService transaction coordination and hardware safety |

## 5. Display and wake source control (approved 3B and 4)

The application has sole control of ordinary display sleep/wake policy. The framework must not automatically wake on USB, touch, buttons, wrist tilt, a message or startup; it must not implement an automatic inactivity timeout or reset that timeout on input. The supplied initial application will implement the previous defaults using the new mechanisms.

Proposed public API (illustrative names, exact signatures not yet finalized):

```cpp
display::wake();
display::sleep();
display::is_awake();
display::set_brightness(40);
// Read requested/applied state and errors through the display status API.
```

Application timers implement any desired timeout. Screen selection and display power are independent: selecting a screen while asleep must not implicitly wake it. The application may select any registered screen before requesting a wake. Preserve blank rendering and show only after a correct initial frame is ready. Hardware errors are reported, not silently ignored.

Hardware source control is independent of subscriptions and display wake policy. The conceptual interface includes:

```cpp
input::set_enabled(Source::Touch, true);
input::set_enabled(Source::Wrist, false);
```

Disabling a controllable source should stop its hardware activity when possible, without disabling unrelated features. For example, disabling wrist detection must not disable the step counter. Source availability and applied state must reflect real hardware constraints; not every physical source can be switched off. Receiving a source's events does not require the display to wake. The application chooses how to handle each event.

### 5.1 Display status and shutdown (approved 20)

Expose requested and applied state and actual transition errors. The discussed state names were `Sleeping`, `Waking`, `Awake`, `SleepingPending`, `Fault`; final enum names/signatures are not frozen. Deliver display transition notifications. `is_awake()` must have a documented relationship to the actual applied state.

Confirmed PowerService shutdown is the exception to application control: it can force UI/display suspension, disable input as needed for quiescence, prevent application wake from defeating the transaction, and coordinate restoration after an aborted shutdown. Preserve existing exact-transaction acknowledgements and recovery, conservative external power safety and emergency hardware cutoff. Do not treat a POWER long press as unconditional shutdown. Shutdown confirmation UI and ordinary behavior belong to the application.

## 6. Event system (approved 5B, 17, 18 and 22)

### 6.1 Dispatch

```mermaid
flowchart TD
    H[Hardware or service notification] --> Q[Bounded bridge]
    Q --> F[Subscribed global application handler]
    F --> C{Consumed?}
    C -->|Yes| E[Stop propagation]
    C -->|No| V{Active visible screen subscribed?}
    V -->|Yes| S[Screen handler]
    V -->|No| E
```

- A global application handler receives subscribed events even while the display is asleep.
- If not consumed, forward to the active visible screen when that screen subscribes to the event. Inactive screens do not receive ordinary screen events; lifecycle and timer callbacks have their own rules.
- Screen-specific event subscriptions and global subscriptions are configurable. Unsubscribe when information is unnecessary; avoid waking WatchUI for unrelated service updates. Internal framework processing required for safety, input state and rendering must remain correct independent of application subscription choices.
- Existing component snapshots remain authoritative. Do not create a duplicate hardware or service database in WatchUI. Use existing getters directly. An event hint may be coalesced or dropped; expose enough diagnostics to reconcile state.
- All application event callbacks run in WatchUI, not ISR, Main, MeshCore or NimBLE context.
- Bounded queue(s) preserve observed button/touch transitions and ordering wherever possible. Coalesce replaceable status updates (e.g. battery/GPS status), expose overflow/drop counters and recover from authoritative snapshots. Never block producers waiting for UI. Hardware observations can themselves coalesce; do not guarantee lossless physical edge capture or invent unobserved events.

### 6.2 Required event information

The following inventory records the discussed scope. Some events exist already; others require derivation or safe integration. Availability, payloads, timestamps, sequence/revision semantics, subscription and overflow behavior must be documented. Do not imply that these are already implemented event types.

| Category | Required information |
|---|---|
| BOOT | Press, release, derived short/long press |
| POWER | Press, release, PMU short/long press; existing confirmation sequence |
| Touch | Press, movement, release, coordinates; safe cancellation/reconciliation |
| Touch gestures | Tap, double tap, long press, swipe in each direction |
| Motion | Wrist tilt, orientation, stationary, significant motion; other motion/step status available through existing snapshots |
| Battery | Charger connected/disconnected and battery status changes |
| Display | Waking, awake, sleeping, asleep, errors/status |
| Screen | Enter, exit and lifecycle callbacks |
| MeshCore | Message received, state/data/inbox changes, tracked command completion |
| GPS | Fix acquired/lost, status changes |
| Bluetooth | Connected/disconnected, pairing information, authenticated |
| Timer | Application/screen timer expiration via owner callback |
| LVGL | Widget clicks, scrolling, sliders and existing EEZ action/event callbacks |

Protect sensitive pairing data; do not log passkeys or credentials. Actual Bluetooth pairing-event semantics must be checked against the existing transport API. Use existing component APIs for data and commands, including:

| Component | Existing read API |
|---|---|
| Battery | `hardware::axp2101::get_battery_state()` |
| Buttons | `hardware::buttons::get_status()` |
| Motion | `hardware::bhi260ap::get_status()` |
| GPS | `services::gps_service::get_status()` |
| Time | `services::time_service::now_utc()` |
| MeshCore | `meshcore::get_application_status(out)` |
| Shutdown | `services::power_service::get_status()` |

## 7. Screen classes and lifecycle (approved 6 and 7B)

Each screen has its own C++ source file/class, registered with an EEZ screen ID. Use static screen instances, not dynamically allocated screen objects. A base class provides optional default no-op implementations, so the user overrides only what is needed. The agreed conceptual interface is:

```cpp
class Screen {
public:
    virtual void init() {}
    virtual void on_enter() {}
    virtual void on_exit() {}
    virtual void on_wake() {}
    virtual void on_sleep() {}
    virtual bool on_event(const UIEvent &event) { return false; }
    virtual void on_timer(TimerId id) {}
    virtual ~Screen() = default;
};
```

`UIEvent` and `TimerId` are proposed types. Final headers/signatures must be documented in the relevant increment.

| Callback | Contract |
|---|---|
| `init()` | Once after EEZ creates the relevant screen objects |
| `on_enter()` | When the screen becomes selected, including selection while asleep |
| `on_exit()` | Before another screen is selected |
| `on_wake()` | Before the selected screen is rendered and display becomes visible |
| `on_sleep()` | Before display enters sleep |
| `on_event()` | Unconsumed subscribed event for the active visible screen |
| `on_timer()` | Eligible timer owned by this screen expires |

Selection and visibility are different. Do not issue false wake/sleep callbacks just because the selected screen changes, or duplicate enter/exit callbacks for a single transition. Detailed handling of animations, nested navigation, failed transitions and selection during a callback must be resolved in the screen-management increment. Document actual behavior explicitly.

Illustrative use:

```cpp
static MainScreen main_screen;
navigation::register_screen(SCREEN_ID_MAIN, main_screen);
// Later in application event handling:
navigation::show(SCREEN_ID_MAIN);
display::wake();
```

Example sequence:

```mermaid
sequenceDiagram
    participant A as Application
    participant N as Navigation / display controller
    participant S as SettingsScreen
    participant M as MainScreen
    A->>N: sleep()
    N->>S: on_sleep()
    Note over N: Display sleeps
    A->>N: show(MAIN) after wrist event
    N->>S: on_exit()
    N->>M: on_enter()
    A->>N: wake()
    N->>M: on_wake()
    Note over N: Render complete frame, then show panel
```

## 8. Application timers (approved 8, 9 and 10A)

Provide a shared **fixed pool of 32 timers** for the global application and screen owners, integrated into the existing WatchUI task scheduler. No new timer task, unbounded allocation or mandatory periodic application poll.

The agreed conceptual operations are start, stop, restart and is_running. Start specifies ID, interval in milliseconds, repeating/one-shot behavior and eligibility mode. Timer IDs are scoped to owners; document actual ownership syntax and error behavior. Global application timers reach the global application owner; screen timers call their owning screen's `on_timer()`, according to eligibility.

| Mode | Eligibility |
|---|---|
| `Always` | Runs regardless of display state (including an owning screen that is not visible) |
| `DisplayAwake` | Runs only while display is awake |
| `ScreenVisible` | Runs only while owning screen is visible |

Ineligible timers suspend without forcing CPU wake. On becoming eligible again they restart with the normal interval, rather than catch up missed expirations. Repeated timers must not accumulate missed callbacks or run a catch-up burst. Use monotonic time and the next eligible deadline. A timer may be manipulated by its owner from callbacks; document mutation and capacity semantics. No automatic application timeout is embedded in the timer manager.

```mermaid
flowchart TD
    E[Pending event] --> W[WatchUI loop]
    W --> C[Deliver bounded work]
    C --> D[Compute earliest eligible deadline]
    L[LVGL deadline when active] --> D
    T[Application and screen timers] --> D
    G[Gesture/input deadlines] --> D
    D --> S[Wait for notification or deadline]
    S --> W
```

Illustrative screen code:

```cpp
void MainScreen::on_wake() {
    update_clock();
    timer::start(TimerId::Clock, 1000, true, TimerMode::ScreenVisible);
}
void MainScreen::on_timer(TimerId id) {
    if (id == TimerId::Clock) update_clock();
}
```

## 9. Touch and gesture handling (approved 11, 12C and 13)

Provide three distinct information levels: raw touch samples/transitions, recognized gestures, and native LVGL/EEZ widget events. Global application handling precedes screen handling. The application must be able to consume input so it does not reach a widget when appropriate. Keep native widget interactions available when not consumed.

```mermaid
flowchart TD
    R[Observed raw touch] --> I[Input / gesture arbitration]
    I --> A[Global application handler]
    A --> C{Consumed?}
    C -->|No| S[Active screen handler]
    S --> D{Consumed?}
    C -->|Yes| X[Suppress or cancel pointer sequence safely]
    D -->|Yes| X
    D -->|No| L[LVGL input processing]
    L --> W[EEZ widget action]
```

This diagram states intended ownership/propagation, not a finalized arbitration algorithm. Recognition may require a complete touch sequence or a deadline; an LVGL action already executed cannot be undone. Exclusive gesture capture must be chosen before the relevant input is forwarded, and cancellation must not generate a synthetic click. The exact arbitration/deferral mechanism is an open engineering decision (see section 14).

- The application decides whether the waking contact is consumed or forwarded; safe default is consume until release. Forwarding must be explicit, consistent and safe for the entire contact sequence.
- Provide configurable gesture recognition and individual gesture enables. Use real observations and one-shot deadlines instead of continuous gesture polling. Discussed initial example thresholds: long press 600 ms, double tap 300 ms, swipe distance 60 px, tap tolerance 15 px. These were illustrative configuration defaults, not measured hardware thresholds or a frozen ABI.
- Raw coordinates, press/movement/release and cancellation behavior must remain available. Preserve existing driver limits: only observed reports, primary contact tracking, no fabricated positions or edge chronology. Queue overflow, mode change, faults or contact replacement must cancel/reconcile safely.
- BOOT short/long classification is derived, unlike POWER classification from PMU hardware. Its timing and coalescence behavior must be defined and documented before implementation.

## 10. EEZ and navigation integration (approved 14C, 15 and 16)

Support both direct EEZ screen navigation and C++ navigation via the framework. Observe/coordinate actual LVGL screen lifecycle while keeping EEZ's generated screen index synchronized. No duplicated lifecycle callbacks, no required manual edits to generated code, no application policy inserted into generated files. The mechanism must account for the actual generated code and animation semantics. Do not route all navigation around EEZ's internal state.

Intended layout (exact CMake dependency wiring and compatibility migration to be settled during implementation):

```text
watch_ui/
  designer/                   # user-maintained EEZ project
  generated/                  # unmodified generated LVGL export
  LvglPort/                   # hardware rendering integration
  watch_ui/                   # framework implementation and public API
  application/                # user-owned application
    CMakeLists.txt
    Application.cpp
    Application.h
    DisplayPolicy.cpp
    Actions.cpp
    Settings.cpp
    screens/
      MainScreen.cpp
      MainScreen.h
      ChargingScreen.cpp
      ChargingScreen.h
      PairingScreen.cpp
      PairingScreen.h
```

Additional supporting headers may be needed. The three existing EEZ screens receive corresponding static screen classes. Future Settings, GPS, Messages or Shutdown screens are examples, not required generated screens in this initial migration. Do not manufacture additional EEZ objects or replace the user's designs. All ordinary watch application code belongs under `application/`; the user can replace it without rewriting framework internals.

Workflow for adding a screen: design in EEZ Studio; export generated files; create a C++ screen class in its own files; register it; implement desired callbacks. The build integration must allow adding source files through the documented application registration workflow, with no ordinary framework changes. Native EEZ actions may call application code; both EEZ and C++ navigation must trigger the same lifecycle contract.

## 11. Application-owned settings (approved 19B)

The application defines its own settings structure, validation, defaults and persistence. It uses existing NVS public APIs in a separate application namespace. Provide a documented versioned-settings example, with explicit commit/error handling and no unrelated key deletion. Do not impose a fixed framework-owned watch settings schema or change MeshCore's persisted settings. Hardware/component operations still go through their public contracts and owner boundaries. The exact initial application persistence schema/key names are not yet approved; distinguish an example from a production storage change.

## 12. Initial application migration (approved 21B)

Provide a working application scaffold that preserves current user-visible behavior while relocating policy into user-owned source. The framework must not contain those policy defaults itself.

| Behavior | Initial application default |
|---|---|
| Startup | Display on |
| Brightness | 40% |
| Inactivity | Sleep after the application-configured inactivity interval on battery (historical 10 s; user-published default now 5 s) |
| Touch wake | Enabled |
| Wrist wake | Enabled; current behavior does not extend an already awake inactivity deadline |
| Physical buttons | Existing BOOT press / POWER short and confirmation wake behavior; preserve original activity handling |
| USB connected | Stay awake using normal charger detection, including fully charged state; disconnect starts a new inactivity interval |
| Wake screen | Previously selected screen |
| Waking touch | Consumed by default |
| Message wake | Disabled |
| Touch held | Preserve existing held-contact inactivity protection |
| Application content | Preserve existing EEZ screens and designer values; no invented UI content or application features |

The application owns the inactivity timer, which inputs restart it, USB hold and the screen to select. It can change these independently per screen or state. The original framework behavior is a migration baseline, not a permanent constraint on future application policy. Preserve the Stage 7 display sleep fix and coordinated shutdown behavior. Use the existing WatchUI task and event-driven deadlines; remove the mandatory application tick by completion. During incremental migration, explicitly record temporary compatibility behavior, and remove temporary shims that are no longer needed by the completed design.

## 13. Implementation plan and acceptance gates

These are planned development increments, not completed features. Each delivery should be buildable, preserve functionality and include updated documentation. If an increment depends on a later interface, use a clearly documented compatibility boundary or obtain approval to combine/reorder steps; do not silently introduce temporary production behavior that breaks existing use. The gates below specify relevant checks to perform, not additional user-mandated physical test campaigns.

| Step | Scope | Increment acceptance evidence to record | Status |
|---|---|---|---|
| 8.1 | Framework foundation | Existing task/Startup ownership; explicit display control/status; separate user application; safe blank-wake/full-frame/show/sleep; shutdown transaction regression; preserve behavior during transition | Implemented; host checks and native startup passed; user-published; known wrist-wake issue |
| 8.2 | Event system | Global dispatch, subscriptions, sleeping global handler, bounded delivery, status coalescing, overflow/reconciliation, producer nonblocking, all callbacks on owner; screen routing implemented in 8.4 | Implemented; host checks and native startup passed; user-published |
| 8.3 | Application timers | Exactly 32 shared slots, ownership, one-shot/repeat, eligibility modes, stop/restart/query, no catch-up, callback mutation, no new periodic wake or task | Implemented; host checks and native startup passed; user-published; screen-owner public integration implemented in 8.4 |
| 8.4 | Screen management | Static registration, once-only init, enter/exit/wake/sleep ordering, selected versus visible, selection while asleep, both EEZ/C++ navigation, no duplicates or stale generated screen index | Implemented; host checks and native startup/display wake passed; user-published |
| 8.5 | Input and gestures | Raw inputs, BOOT/POWER semantics, configurable source/gesture handling, wake-contact choices, exclusive gesture arbitration, LVGL cancellation, coalescence and overflow recovery | Implemented; native startup and battery wrist wake without workaround confirmed; user-published `d7adbf3` |
| 8.6 | Initial application | Main/Charging/Pairing classes; preserve migrated startup, brightness, wake, USB and 5 s timeout policies; framework policy-free; no mandatory application tick; application-owned settings and workflow | Implemented; host regression and native startup passed; user accepted and published `4344224` |
| 8.7 | Final documentation, internal regression and cleanup | Current public references, owner boundaries, integrated host regression, build manifest audit and safe deletion | Delivered; host regression passed; local cleanup/build and publication pending |
| 8.8 | Reference watch application | User describes behavior; implement agreed behavior in application classes using the framework; explain implementation | Planned; behavior requirements not yet specified |

**Current next step:** Apply the Stage 8.7 documentation/cleanup overlay to `4344224b1d76176d501568650ba50fbcbdb2ebf3`, remove the obsolete uncompiled `watch_ui/watch_ui/WatchApplication.cpp` locally, reconfigure/build/flash and publish only when the user chooses. Then agree the Stage 8.8 reference application behavior and implement it in the application directory. Stage 9 follows Stage 8.8. See [regression and cleanup](watch_ui/Regression.md).

## 14. Decisions still open

The approved architecture is not permission to invent important details. The following items were explicitly left open or arise from the agreed requirements and must be resolved before the relevant implementation. They are engineering questions, not additional approved decisions. Routine non-material implementation details may be chosen consistently with the requirements and documented.

| Open item | Resolve before | Required outcome |
|---|---|---|
| Public API signatures, owner validation, command acceptance/completion semantics, transition requests during callbacks | 8.1 / relevant API | 8.1 resolved for display API; see `Display.h` and increment log. Later event/timer/navigation interfaces still open. |
| Staged migration and application CMake dependency layout, old hook compatibility, any file moves/deletions | 8.1 | 8.1 uses same component, application-owned `sources.cmake`, retained compatibility path and headers; no required deletions. Native build verified. |
| Event queue capacities, per-pass budgets and payload sizes | 8.2 | Resolved Q-B: 64 FIFO, 16 callbacks/pass, 32-byte maximum record and 9 latest-value slots; native RAM observations recorded in section 16; timing unmeasured |
| Event capture sources, subscription union, observed-transition ordering and recovery semantics | 8.2 / 8.4 / 8.5 | E-B hybrid implemented; screen union/routing implemented in 8.4, raw touch arbitration and derived BOOT classification implemented in 8.5 |
| Timer ID/owner representation, duplicate/start/restart semantics, capacity errors, eligibility defaults | 8.3 | T-B resolved; shared static-owner pool, global public API and public screen owner binding implemented |
| EEZ direct-navigation observation, transition completion and asleep selection, nested callbacks | 8.4 | N-B/S-B approved and implemented; native build/startup and subsequent display wake verified; individual physical navigation/lifecycle checks remain unverified; see Screens.md |
| Exclusive touch gesture arbitration and wake-contact forwarding | 8.5 | I-B/W-B approved and implemented; native startup and wrist wake confirmed; extended physical gesture checks deferred; see Input.md |
| BOOT classification thresholds and gesture timing defaults | 8.5 | T-B approved with original defaults; implemented; see Input.md |
| Initial settings persistence schema, if actual persistent settings are required rather than documented example | Future application work | 8.6 retains volatile settings and documents versioned NVS example only. No production namespace/schema/persistence change without approval. |
| Generated `ui_tick()` service schedule after removal of mandatory application tick | 8.3 / 8.4 | G-B resolved for work-triggered/explicit refresh in 8.3; navigation transition refresh implemented in 8.4 |

An open item may be resolved through a later user-approved decision. Record the chosen option, rationale and date in section 15 or the increment log; do not erase the history of the decision.

### 14.1 Stage 8.2 engineering proposal — Q-B + E-B approved

Prepared 2026-12-04 after checking the published Stage 8.1 tree. The user approved Q-B and E-B ("I follow your recommendation") on 2026-12-04; the alternatives below retain the original rationale. The implementation and evidence are recorded in section 16.

**Choice 8.2-Q — Event queue capacity and delivery budget**

| Option | FIFO capacity | Maximum FIFO events per owner pass | FIFO payload storage upper bound (32 bytes per record) |
|---|---:|---:|---:|
| Q-A | 32 | 8 | 1 KiB |
| Q-B (recommended) | 64 | 16 | 2 KiB |
| Q-C | 128 | 32 | 4 KiB |

Use a statically allocated fixed-size event record with a compile-time size check; actual record size and total RAM including bookkeeping/status coalescing storage must be reported after compilation. The FIFO is separate from the existing 64-slot core EventBus and existing 16-report touch reconciliation buffer. Larger FIFO capacity tolerates more bursts but does not make upstream hardware or the core EventBus lossless. The delivery limit bounds callbacks before returning to display/LVGL/shutdown work. Additional queued work must reschedule without waiting indefinitely, using the existing scheduler's fairness convention. No new task, heap allocation or periodic poll. Use a separate fixed latest-value slot per replaceable status type (exact type inventory to be documented). Deliver observed edge/command/message notifications in FIFO order; do not claim chronological ordering across independent producers. Drop newest on full, count drops/high-watermark, signal reconciliation and retain authoritative snapshots. Status coalescing is intentional; count it separately from lost edge notifications. Recheck safety before dispatch and defer commands requested in callbacks.

**Choice 8.2-E — Event acquisition**

- E-A: Reuse the existing typed EventBus only. Minimal source changes, but battery status, display transitions, pairing and shutdown confirmation are not all represented by the existing variant. Upstream drops/coalescence cannot be recovered from hints alone. Does not meet the full event requirement by itself.
- E-B (recommended): Hybrid. Reuse typed EventBus for existing notifications, supplement with relevant cached hardware/service snapshot changes, and use narrow producer notifications where no suitable event exists (notably BLE link/authentication/passkey-availability changes). Do not duplicate delivery of one observed transition through both paths; identify one authoritative capture path per event type. Main-only EventBus registration/dispatch, bounded nonblocking forwarding; verify available subscription slots, do not silently expand the core registry. Existing core queue remains 64, registry 32, budget 16. Bluetooth's existing get_status takes its data mutex with portMAX_DELAY; avoid introducing repeated blocking reads in Main or WatchUI. Publish sanitized BLE change hints from the producer at safe boundaries; never queue or log passkeys; use the existing protected getter only when the application explicitly needs current pairing data, with its documented task-context constraints. Continue the separate mandatory pointer/safety bridge. A subscription union (application plus future active visible screen) filters optional forwarding; recheck current subscriptions at delivery, do not replay old edges merely because subscription changed. Use current component getters for startup and overflow reconciliation. No application callback from Main, NimBLE or MeshCore. Screen handler integration follows 8.4; gesture recognition and BOOT short/long classification follow 8.5. Replace the transitional policy input with event delivery where feasible, retaining the deadline shim until 8.3 and accepted-pointer activity/reconciliation semantics independently of raw touch events. Preserve the existing default behavior and don't introduce a new application feature.
- E-C: New dedicated producer-level notification path for every hardware/service component. Greater control over capture latency and upstream EventBus dependence, but larger cross-component changes, regression risk, and possible RAM overhead; still cannot reconstruct physical transitions missed by hardware.

Approved package: **Q-B + E-B**. Capacity estimates are for FIFO records only, not measured firmware RAM. A new periodic wake is not intended; actual latency, power and stack footprint require measurement. Wrist-wake is a known pre-existing physical issue; investigate separately in 8.5, not a reason to fabricate events or redesign motion hardware during 8.2.

### 14.2 Stage 8.3 engineering proposal — T-B + G-B approved

The approved 32-slot static pool, owner-task execution, three eligibility modes and restart-with-full-interval/no-catch-up semantics remain unchanged. The user selected B for both choices on 2026-12-04. The alternatives below preserve the original decision rationale; actual implementation and evidence follow in section 16.

**Choice 8.3-T — Timer identity and ownership**

- T-A: A single global ID namespace. Simple lookup, but IDs must be unique across all screens and application code. Does not satisfy the agreed per-owner identity contract without extra bookkeeping; not recommended.
- T-B (recommended): Numeric `TimerId` (proposed `uint16_t`) scoped to a static owner. Global application uses the simple `timer::start/stop/restart/is_running` functions. Future screen classes obtain an owner-bound timer interface in 8.4; screen IDs/owner mapping are not hardwired to generated screen indices. Different owners may use the same local ID without conflict. Same shared pool, no additional tasks or heap allocations. `start` inserts or replaces the matching owner/ID, restarting its interval; replacing an existing entry succeeds even when the pool is full. `stop` frees the slot, and a one-shot frees it before its callback. `restart` resets a still-registered timer (including a suspended timer), but a stopped/expired timer must be started again. `is_running` means registered, including suspended; eligibility can be exposed separately. New timers when full return `ESP_ERR_NO_MEM`; zero intervals/invalid modes return `ESP_ERR_INVALID_ARG`; unknown IDs for restart/stop return `ESP_ERR_NOT_FOUND`; wrong-owner operations return `ESP_ERR_INVALID_STATE`. These are proposed contracts, not implemented signatures. Default mode `DisplayAwake` (explicit `Always` for asleep execution). `ScreenVisible` is for screen owners only; reject for the global owner, and do not invent screen visibility before 8.4. Use monotonic microseconds internally, milliseconds at API boundary. Bound dispatch to at most one expiration per slot per owner pass, recheck current ownership/eligibility and mutation before callbacks, release one-shots before dispatch, and defer newly started/restarted timers to a subsequent pass; avoid stale callbacks and catch-up. All normal timer callbacks suspend during PowerService quiescence regardless of mode, resume eligible timers with full intervals, and cannot block shutdown. The framework only supplies timing mechanisms; default application uses a one-shot inactivity timer, preserving USB/held-contact protections and the published 5 s default. Retain the temporary input snapshot reconciliation hook until 8.5/8.6, but remove the old policy deadline shim and mandatory application tick.

**Choice 8.3-G — Generated EEZ `ui_tick()` scheduling**

- G-A: Remove `application::tick()` but retain a fixed 100 ms `ui_tick()` while the display is awake. Preserves periodic evaluation for future generated bindings, but still imposes a mandatory periodic wake and unnecessary work for this export.
- G-B (recommended): Refresh generated bindings on wake before the complete initial frame and at bounded application-event/timer/input work boundaries before rendering. Add explicit owner-only request for generated refresh if useful; user can start an eligible periodic timer when a future EEZ design actually needs recurring binding refresh. No separate periodic generated tick by default. Keep normal LVGL timer/animation/pointer deadlines and generated internal screen bookkeeping. Avoid a feedback loop where refreshing LVGL continually schedules another generated tick. In 8.4 extend the same refresh mechanism to native/application screen transitions. This fits the current published export: `tick_screen_main`, `tick_screen_charging`, and `tick_screen_pairing` are empty; `ui_tick()` only calls the generated current-screen dispatcher. Future generated code needing periodic reevaluation must request it explicitly, documented in the application development guide. No generated source changes.
- G-C: Only call `ui_tick()` on explicit application request and initial wake, leaving all subsequent binding refresh entirely to the application. Minimal automatic work, but easier to miss updates after events/actions/navigation; less convenient than G-B.

Implementation must retain callback owner checks, bounded scheduling, safe deferred display transitions, shutdown transaction/recovery, event subscriptions and existing generated source unchanged. Native ESP-IDF toolchain unavailable in assistant environment; perform real host regression tests and report native/physical checks separately. User approved T-B + G-B before implementation; see section 16. 

### 14.3 Stage 8.4 engineering proposal — N-B + S-B approved

Prepared 2026-12-04 against published Stage 8.3 commit `4adefb45bb7cd33806073632fb22b7a72d3dd62e`. The following choices refine approved discussions 6, 7B, 14C, 16, 17 and T-B. The user selected B for both choices on 2026-12-04; the alternatives below retain the original rationale. Implementation is recorded in section 16. Preserve both EEZ-native and application navigation, the generated files, selected/visible separation and the 32-slot timer pool.

**Choice 8.4-N — EEZ navigation gateway**

- N-A: Observe LVGL screen start/loaded events and reconcile the framework with native generated `loadScreen()` calls; C++ navigation uses the same generated function. Less build integration, but native navigation may update EEZ's private current-screen index before the framework sees the transition, making pre-selection `on_exit()` and deferred nested navigation less predictable. Asleep selection needs extra coordination.
- N-B (recommended): A single owner-controlled, deferred navigation gateway for C++ and native EEZ actions using `loadScreen()`. Leave generated files unchanged. Proposed build integration: compile only generated `ui.c` with a source-local symbol rename (`loadScreen=watch_ui_generated_loadScreen`), and provide the normal C-linkage `loadScreen()` entry point as a framework adapter. The original generated implementation remains responsible for updating `currentScreen` and invoking its fade; observe LVGL completion to establish actual visibility. Verify the source-specific compile definition and linking in the ESP-IDF component; native toolchain acceptance is separate from host checks. The current `ui_init()` calls `loadScreen(SCREEN_ID_MAIN)` in the same translation unit, so that known initial selection is a special startup path: initialize/synchronize the framework after generated objects exist, before any first visible frame. Inspect future regenerated exports for any new internal navigation calls not passing through the adapter. Direct raw `lv_screen_load*()` calls bypassing generated screen bookkeeping are not supported navigation; do not silently claim they synchronize EEZ. No modifications to the EEZ design/export. Both supported routes submit requests; last pending request wins at safe owner boundaries, never recursively inside callbacks/LVGL. Select a registered screen while asleep without waking the panel; defer the physical generated load until rendering resumes. On wake load the selected target, invoke `on_wake()` before first visible rendering, service necessary transition work while blank and show only after a correct complete frame. Preserve the existing generated 200 ms fade when navigating awake. Detect failures; no fake completion/visibility or automatic display wake from navigation.

**Choice 8.4-S — Screen binding, lifecycle and routing during transitions**

- S-A: Treat a newly selected screen as immediately visible for timers and routing whenever the display is awake. Simpler state, less queue bookkeeping, but can send input or stale queued events to a screen not yet visible during the EEZ fade. Not recommended.
- S-B (recommended): Keep logical selection, transition completion and actual visibility separate. Register static screen instances with explicit EEZ ID and generated LVGL object (e.g. `navigation::register_screen(SCREEN_ID_MAIN, objects.main, main_screen)`), validating IDs, duplicate registrations and object identity; no independent heap registry and no arbitrary new screen-count cap (derive registry size from the generated ID range). Initialize registered instances once after objects exist, then enter the initial selected screen. Use an owner-bound member API such as `start_timer`, `stop_timer`, `restart_timer`, `is_timer_running` and `subscribe`/`unsubscribe` on each screen; the global application retains its existing public timer/event API. Exact names may be finalized during implementation. Screen timers are scoped to the static instance; `Always` remains eligible for registered inactive screens/asleep, `DisplayAwake` for registered screens whenever display is awake, and `ScreenVisible` only for the loaded visible owner. All suspend for PowerService hold. No new timer pool or task. On a committed selection change call old `on_exit` then new `on_enter`, even asleep; repeated selection of same ID is a no-op. `on_wake`/`on_sleep` describe display power transitions, not every navigation; no duplicate lifecycle for completion or animation. During an awake fade, screen-specific event delivery and ScreenVisible timers suspend until the selected screen is actually loaded. Global subscribed events continue. Failed display/transition must not enable screen-visible routing/timers. On forced shutdown honor existing transaction, prevent normal routing and restore prior applied display state safely. Use static subscription masks and effective producer union of global plus loaded visible screen. Deliver subscribed global handler first, then unconsumed event to the still-eligible screen; capture recipient eligibility when enqueueing, recheck subscriptions and screen selection generation when dispatching, invalidate old screen routing on departure, preserve pending global deliveries and do not replay stale screen-only input onto a different screen. Use bounded side bookkeeping if needed (estimate 4–8 bytes per 64 FIFO / 9 status records, roughly 292–584 B before other registry/mask state; not a measured cost); keep the 32-byte UIEvent payload cap. Retain the approved 16 callback budget per pass, accounting for up to two handlers per event; do not starve rendering/shutdown or introduce polling. Refresh EEZ at navigation/wake/work boundaries using existing event-driven mechanism, no compulsory tick. Add minimal static classes/registrations for the current Main, Charging, Pairing screens to integrate/test the framework in 8.4; do not invent display contents or charging/pairing policy. Full user application migration remains 8.6. Document exact callback order, transition/recovery semantics, supported navigation paths, per-screen timer/event APIs, actual RAM estimate and host/native checks.

Approved package: **N-B + S-B** (user replied B on 2026-12-04). The tradeoff is modest build/registry/routing complexity in exchange for predictable callback order and no stale events on the wrong screen. No new dependencies, tasks, periodic application tick, generated source edits or hardware changes are proposed. Native ESP-IDF compilation, physical transitions and actual power use require separate evidence. Retain the existing known wrist-wake issue until 8.5.

### 14.4 Stage 8.5 engineering proposal — I-B + W-B + T-B approved

Prepared 2026-12-04 from the actual published Stage 8.4 tree. User replied `b`, approving I-B/W-B/T-B with the original 600/300/60/15/600 thresholds and opt-in wrist diagnostics. The alternatives below retain the original rationale; actual implementation follows in section 16.

**Choice 8.5-I — Raw touch / gesture arbitration**

- I-A: Always forward touch immediately to LVGL and observe gestures alongside it. Responsive native widgets, minimum buffering, but cannot guarantee exclusive gestures or undo actions already executed. Not sufficient by itself.
- I-B (recommended): Per-contact ownership. Default is responsive native LVGL passthrough, with subscribed raw events handled global-first, then the eligible visible screen, before the corresponding pointer operation. A handler can consume/capture at press (or a preconfigured capture rule can reserve the entire contact before forwarding). Captured contact is exclusively application-handled until release/cancel; do not replay an unhandled captured gesture as a synthetic widget click. Consumption later in a forwarded contact cancels remaining LVGL interaction safely, but cannot undo callbacks already executed. Optional gesture recognition in passthrough mode is observational, not retroactively exclusive. Provide a clear, documented API for early capture and cancellation; return-value handling must distinguish observation from exclusive ownership. Use bounded observed reports and owner-context dispatch rather than feeding the same raw event once through the queue and once through the pointer path. Preserve global-then-screen routing, current recipient/visibility checks, independent event delivery for other sources, existing safety checks and bounded scheduling; no unbounded buffering, polling or new task. On overflow, invalid mode/coordinates, replacement of primary contact, navigation, shutdown or fault, cancel/reconcile without synthetic clicks or inferred missing edges. Preserve native widget responsiveness and the existing application inactivity/held-contact behavior.
- I-C: Delay all LVGL input until the recognizer has classified every gesture (possibly waiting for double tap or long press). Stronger exclusive arbitration, but visible button/drag latency, awkward sliders/scrolling, larger buffering and replay complexity. Not recommended as a universal policy.

**Choice 8.5-W — Waking contact and independent source controls**

- W-A: Always discard waking contact until release. Safe and simple, but not the agreed full application control.
- W-B (recommended): Application chooses Consume (default) or ForwardIfHeld for a waking contact. The latter forwards only a verified still-held primary contact with valid coordinates and matching identity/sequence in active mode after the selected screen is visible. A contact already released during the blank wake, ambiguous replacement, overflow or invalid mode is not replayed; do not invent clicks or replay coordinates from an old screen. Keep the chosen disposition through contact end/cancellation; reset for a new contact. Preserve the application's ability to select a screen or leave the display sleeping. Separate hardware source enablement, event subscription and decision to wake. Touch hardware may be disabled independently (including while awake); distinguish active/wake-only/sleeping requests and actual hardware status. Wrist feature enable uses existing BHI mailbox without disabling steps. For physical BOOT/POWER, distinguish logical input delivery controls from hardware/CPU wake and mandatory PMU safety; no disable of emergency cutoff or PowerService interlocks. Other sensor/service features use their existing APIs. No normal event automatically wakes the display in framework code.
- W-C: Replay every waking contact, including completed taps occurring before the display is visible. Can activate an unseen/changed widget and requires ambiguous reconstruction; not recommended.

**Choice 8.5-T — Gesture timing and BOOT classification**

- T-A: Fixed hardcoded thresholds, simple release-only BOOT classification; not sufficiently configurable.
- T-B (recommended): Configurable defaults: long touch 600 ms, double-tap window 300 ms, minimum swipe distance 60 px, tap movement tolerance 15 px, BOOT long threshold 600 ms. Single tap is emitted at release when double tap recognition is disabled; when both are enabled, defer single tap for the double-tap window and emit only DoubleTap on a qualifying second tap (nearby within tap tolerance and same eligible context). Recognize cardinal swipe on release using dominant axis, require distance threshold; long press at the threshold if still valid and held, once per contact, with no tap afterwards. If release/report ordering, ownership change or overflow is ambiguous, cancel classification rather than invent a gesture. Explicit individual gesture enable settings; default application need not enable unused recognizers or incur their deadlines. BOOT derives short on observed release below threshold and long once on a known continuous debounced hold at threshold (or on a verified release after threshold if processing was delayed). Initial already-held or unknown state, sequence gaps, faults and shutdown must not generate a fabricated short/long event. Use monotonic observed timestamps when available and one-shot internal deadlines in existing scheduler, not a periodic poll or reserved public timer slot. POWER short/long remain actual PMU classifications (2 s IRQ / 10 s cutoff); BOOT threshold does not modify them. Expose press/release, raw coordinates, recognized gestures, cancellation/status diagnostics and source control as documented owner APIs. Preserve existing default behavior; no new application gestures or screen navigation actions without user approval.
- T-C: Classify all long presses only on release and always emit single taps immediately, including when a later DoubleTap may arrive. Lower deadline overhead, but ambiguous mutually exclusive gestures and no hold-time long-press action.

**Wrist-wake investigation (no sensor substitution proposed)**

- The published `hardware/BHI260AP/BHI260AP.cpp` uses `BHY2_SENSOR_ID_WRIST_TILT_GESTURE` (67), 1 Hz configuration, one-byte frame size, discovered supported mask and a detection callback that increments `wrist_sequence` and sets `wrist_hint`. The pinned Bosch `bhy2_defs.h` confirms ID 67 is wrist tilt, and separately defines ID 57 as wake gesture. ID 57 is not proven to be an equivalent replacement. Step counter ID 52 is independent. Existing driver masks nonwake FIFO interrupts and arms GPIO8 high-level wake; explicit refresh drains FIFO. The current default `DisplayPolicy.cpp` enables wrist and consumes changes of the cached wrist sequence for wake decisions even without a subscribed event. Thus neither a queue drop nor startup enable alone establishes the cause of the pre-existing failure.
- Proposed: keep the current low-power hardware configuration unless evidence justifies a specific change; provide opt-in event/status diagnostics (observed sequence, timestamps, requested/active/supported masks, errors and FIFO counters; if needed bounded IRQ/FIFO counters), with no compulsory polling or continuous accelerometer sampling. Use existing explicit `request_refresh()` to distinguish detection pending in FIFO from actual delivery, if the user chooses physical diagnosis. No claim that wrist wake is fixed until a real detection and display wake is verified. Do not silently add an alternate motion algorithm, different virtual sensor or extra CPU wake source. Any material fallback or sensor reconfiguration requires a separate user decision.

Recommended package **I-B + W-B + T-B**. The full existing screen/timer/event and shutdown contracts remain in force. Exact record layout, queue bookkeeping and deadline/resource costs must be checked and reported; preserve the approved 64-event FIFO, 16-callback event budget, 32 public timer slots and 32-byte record bound unless an additional change is explicitly approved. No production test harnesses or test-only build modes. User approved the recommended package on 2026-12-04.

## 15. Approved decision register

All following choices were agreed in the WatchUI design discussion. Discussion numbering refers to that conversation.

| Discussion | Decision |
|---|---|
| 1–3 | Mechanism/policy separation; 2A single shared application/LVGL task; 3B fully application-controlled normal display behavior |
| 4–5 | Independent hardware source control; 5B global handler then active screen |
| 6–7 | Agreed lifecycle methods; 7B static C++ screen class instances with optional callbacks |
| 8–10 | Timer operations and owner dispatch; Always/DisplayAwake/ScreenVisible; 10A fixed shared pool of 32; no catch-up; restart interval on eligibility |
| 11–13 | Raw touch, recognized gestures and native LVGL events; global then screen; 12C application decides waking-contact consumption (safe default consume); configurable recognition |
| 14–16 | 14C both EEZ-native and application navigation; user-owned application directory; screen-per-class development workflow |
| 17–20 | Configurable global/screen subscriptions; existing component getters authoritative; 19B application-owned settings; explicit display state/errors with shutdown exception |
| 21–22 | 21B migrate existing behavior into application code; bounded, ordered-where-observed delivery, coalescing and overflow recovery |
| 8.2-Q / 8.2-E | Q-B + E-B approved: hybrid capture, 64-record FIFO, 16-callback budget, fixed separate status slots |
| 8.3-T / 8.3-G | T-B + G-B approved: owner-scoped numeric IDs, fixed 32-slot timer pool, work-triggered generated refresh and explicit refresh request; no mandatory tick |
| 8.4-N / 8.4-S | N-B + S-B approved: source-local generated loader rename, deferred gateway, separate selection/visibility, screen-scoped timer/event routing |
| 8.5-I / 8.5-W / 8.5-T | I-B + W-B + T-B approved: per-contact capture, verified held-contact forwarding option, configurable gestures and BOOT timing; original thresholds; opt-in wrist diagnostics only |
| Implementation sequence | Original seven framework increments (8.1–8.7); user clarified 8.7 final documentation/regression/cleanup before 8.8 reference application; Stage 9 follows. Preserve functionality and ask before additional material decisions |

## 16. Progress log — update after each successful increment

**Progress: 8.1–8.6 implemented, native-startup verified and user-published; 8.6 ordinary functional behavior accepted. 8.7 documentation, safe cleanup and host regression delivered; native cleanup build/user publication pending. 8.8 reference application and Stage 9 planned.**

| Step | Implementation | Host regression | Target acceptance | Published commit |
|---|---|---|---|---|
| 8.1 | Delivered | 23 scenarios passed (183,436 assertions); CMake source registration passed (previous delivery record) | Native build/startup verified; accepted for continuation, wrist wake pre-existing issue; individual input/sleep checks not independently confirmed | `fc946483b6ef4bd47d6a8b5273b386dd89c2cfc8` |
| 8.2 | Delivered | Queue 180,247 checks; bridge/core 1,017; default owner 386; custom owner 216; BLE notification fragment 11; stub CMake registration passed | Native build/startup and 312.392 s runtime continuity evidenced by log; user published and requested continuation. Individual event and physical wake behavior not independently verified | `c972ea3e4637a87b92d1f23effc60aa5506bba48` |
| 8.3 | Delivered | Pool 161,418 checks (50,000 model operations); default owner 175 checks / 23 checkpoints; independent owner 131 checks / 16 checkpoints; strict compilation and stub CMake registration passed | Native build/startup verified by 09:42 log; user published and requested continuation; physical timer and power behavior unverified; ScreenVisible public integration deferred to 8.4 | `4adefb45bb7cd33806073632fb22b7a72d3dd62e` |
| 8.4 | Delivered | Queue 159,542 checks / 50,000 model operations; custom owner 264 checks / 13 stages; default owner 35 checks / 4 stages; stalled fade 15 checks; CMake stub 14 TUs | Native build/startup and later display wake verified by Dec 4 12:50 log; user published and requested continuation; individual physical screen transitions/callbacks not independently verified | `c0c1ae1879ff8995c8f9166d8b2aca3740eef36c` |
| 8.5 | Delivered | Model checks 92,380 / 20,000 randomized BOOT holds; default owner 295 checks; custom owner 1,263 checks with 16 maximum combined callbacks/pass; wrist cleanup 12 mocked control-flow scenarios | Native build/startup; user confirmed battery wrist wake after final cleanup, no manual refresh/BOOT; other axes, step counts, power/current and extended gestures not verified | `d7adbf3cecc1c88067eb7e8ba38bf52e7fca3247` |
| 8.6 | Delivered | Actual owner/core/bridge/timer/screen/default app: 1,071 assertions, 211 waits; same baseline suite 1,068 assertions, 211 waits; replacement app 196 assertions, 17 waits; strict C++17/UBSan and stub CMake registration passed | Native build/startup verified; user confirmed ordinary function including requested wake/sleep checks | `4344224b1d76176d501568650ba50fbcbdb2ebf3` |
| 8.7 | Delivered | 8,207 model assertions; actual default owner 274 / 31 waits, replacement owner 150 / 13 waits; strict C++17/UBSan; build manifest audit | Native cleanup build pending | — |
| 8.8 | Planned | Not run | Not started | — |

### 2026-12-03 — Requirements and handover established

- User approved all architectural choices recorded in section 15.
- Starting source baseline: `5d0255e00a7b9d6c8757d06f72d6718f527d2539` (`fixed display sleep`), previously inspected during the discussion.
- User confirmed Stage 7 display sleep works. This is preceding baseline evidence, not a Stage 8 test result.
- Created this Markdown requirements/progress document for user upload to GitHub before implementation begins.
- No Stage 8 firmware changes, tests, release, commit, push or publication performed.
- Next: 8.1 after the user publishes the document and explicitly starts implementation; verify actual current baseline at that time.

### 2026-12-03 — Stage 8.1 framework foundation delivered

- **Actual starting checkout:** `main`, `b8a00b364e71162e57c61457991f152a7371203b` (`added watch ui WATCH_UI_STAGE8.md`). The published handover blob matches the user-uploaded file. The original owner/source/hooks and affected documentation were verified against the GitHub blob IDs. User previously confirmed the Stage 7 display-sleep fix works and published `5d0255e`.
- **Scope:** Only 8.1 implemented. Retain the existing unpinned WatchUI task, priority 4, 16 KiB stack, Startup barrier, 16-entry touch-report bridge, notification/deadline wait, LVGL/EEZ generated sources and safe panel sequence. No new task, queue, storage schema, dependency, generated source, hardware driver, PowerService or SDK configuration change. No release/version change.
- **Implemented display API:** `watch_ui::display::wake()`, `sleep()`, `set_brightness(uint8_t)`, `get_status()`, `is_awake()` in `watch_ui/watch_ui/include/Display.h`. State enum: `uninitialized`, `sleeping`, `waking`, `awake`, `sleeping_pending`, `fault`. Status includes latest requested awake/brightness, applied state/driver-retained brightness, shutdown hold, latched error and revision. Commands only on the UI owner after initialization; acceptance is not execution. Read-only status is task-safe, not ISR-safe. `ESP_ERR_INVALID_STATE` when unavailable/wrong owner/pending or held shutdown/fault; brightness >100 rejected. `is_awake` is true only after successful full-frame show. Commanded state is not a physical measurement.
- **Routine implementation choices, consistent with prior decisions:** Use the existing deferred mailbox convention (latest target before execution; an in-progress transition completes safely, then apply subsequent target), rather than re-entering LVGL from callbacks. A short critical section publishes status copies, with no I/O/callback under it. A temporary `input::set_touch_wake_enabled(bool)` mechanism selects off-screen touch scan/sleep, not automatic display wake; full input source controls arrive in 8.5. The user application and framework are compiled in the same existing IDF component to preserve exclusive owner and avoid circular component dependencies. The user-owned source list is `application/sources.cmake` rather than a second component CMakeLists. No additional material architecture decision made beyond approved scope.
- **Application migration:** `watch_ui/application/Application.cpp` explicitly requests startup wake. `DisplayPolicy.cpp` owns normal 10 s inactivity, 40% brightness, normal charger hold/disconnect timeout, BOOT/POWER/confirmation wake, wrist wake (no awake extension), touch wake and held pointer protection. Actual default values are editable there. `application/Application.h` provides a transitional `PolicyInput` (observed aggregate key/wrist/touch press/charger/touch activity/held pointer), `update_policy`, `next_policy_deadline_us` and `display_changed` hooks, run on the owner. The old Settings type/get/set remain an application-implemented compatibility adapter; original empty hook bodies moved, old `WatchApplication.cpp` is retained as an uncompiled migration notice, old header declarations retained. The user can change normal behavior without editing controller logic. The 100 ms awake app/EEZ tick is retained only until 8.3/8.6; screen classes, unified events/subscriptions/gesture arbitration and final source controls are not yet implemented.
- **Shutdown/faults:** Forced system suspension remains transaction-correlated and takes precedence over normal policy; cancel unexecuted ordinary display power commands, suspend LVGL/panel/touch and acknowledge exact transaction. Restore prior applied awake/asleep state on recovery; ordinary USB wake belongs to application thereafter. Preserve conservative external-power-possible shutdown/System protection, normal charger detection, PMU cutoff and existing service lifecycles. Failures latch actual display/initialization error and remain headless. If app init is never reached, fault cleanup selects touch sleep because no app scan policy exists; no other component is disabled.
- **Source files added (5):** `watch_ui/watch_ui/include/Display.h`, `watch_ui/application/Application.h`, `Application.cpp`, `DisplayPolicy.cpp`, `sources.cmake` (last three under application directory). **Source/build files modified (5):** `watch_ui/watch_ui/watch_ui.cpp`, `include/watch_ui.h`, `include/WatchApplication.h`, `WatchApplication.cpp`, `CMakeLists.txt` (last four relative to existing WatchUI component). No files deleted. The existing generated C list and all dependencies are unchanged.
- **Regression actually run:** External host C++17 compile/link of real owner and actual migrated application with strict `-Wall -Wextra -Werror -pedantic`, ASan and UBSan; published hardware/service headers byte-identical by blob hash. A second external test fixture substituted a policy-free application to verify independence. **23 scenarios, 183,436 assertions passed**, including repeated scheduler/owner/lock/mock-I/O checks. Default behavior, startup last-valid charger retention, touch/overflow/held behavior, settings and independent wrist feature, explicit deferred requests/status/brightness, dark boot and no implicit input/USB wake, no battery inactivity sleep without application policy, explicit sleep on USB, non-reentrant callback requests, shutdown pending/held/recovery/error and init/alloc/render failures. Initial strict host/stub CMake errors were in the external harness and corrected before successful runs. Stub CMake registration passed (8 unique actual source registrations including 5 unchanged generated sources, no legacy duplicate); no full ESP-IDF toolchain available in this environment. No harness, fixture or verification mode included in production overlay.
- **Resource impact:** Existing task/stack unchanged; no new heap allocation, task, polling timer or queue. Small static controller/status and application policy state plus bounded status copy. No new periodic wake; existing cadence retained. Native stack watermark, RAM footprint, timing, power and physical behavior not measured in this increment.
- **Documentation:** Current WatchUI API, application guide, EEZ integration, task/architecture diagrams, PowerService integration, development/roadmap/decisions/validation and navigation indexes updated along with this full living document. Removed flat legacy-document paths in the published tree are linked to their verified Stage 7 historical commit in the affected pages.
- **Delivery:** `meshcoreWatchUltraV2_8.1_source_files.zip` complete repository-relative files. Extract over the exact published checkout; preserve overlapping local user changes first. No Git patch or deletions. Run `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`. Do not erase NVS or format SD. Ordinary startup/display behavior is the practical user acceptance; earlier deferred physical tests are not newly required.
- **Acceptance/publication:** Host implementation passed. Native ESP-IDF build, ordinary startup/display observation and target acceptance not yet supplied. Real shutdown, physical input and actual power measurements remain unverified. No GitHub writes or release. Next: after user acceptance/publication, resolve 8.2 event capacity, capture, subscription union, delivery budget and recovery semantics; do not implement later timer/gesture/navigation decisions prematurely.

### 2026-12-04 — Stage 8.1 native evidence and Stage 8.2 preparation

- User supplied boot log from ESP-IDF 6.1.1, application `b8a00b3-dirty`, compiled 2026-12-04 08:05:31. Startup reached WatchUI task creation, LVGL 9.5.0 rendering-suspended initialization, and commanded 40% display brightness / `WatchUI: Display awake` at 2841 ms. MeshCore ready at 3871 ms (identity valid, SD dataset 257 contacts / 2 channels, LoRa and BLE initialized); motion sensor ready at 7981 ms, virtual sensors 67 and 52 enabled. Automatic light sleep configured, 80–160 MHz; actual residency not measured. Free internal memory after BLE request 199191 bytes, largest block 126976 bytes; PSRAM free 7676328 bytes. USB serial disconnected temporarily, resumed at 31411 ms without a new boot sequence in the supplied excerpt. This is native build/startup evidence, not proof of every functional test.
- User explicitly reports wrist movement does not wake the display and never has. Record as pre-existing issue, not demonstrated Stage 8.1 regression; initialization and sensor enablement do not establish that wrist events are generated. Investigate in 8.5. The user proceeded to publish and requested the next increment, so treat 8.1 as accepted for continuation with the known limitation. Other individual wake/timeout checks, physical shutdown and power measurements were not explicitly confirmed in the supplied evidence; do not mark them as tested/passed.
- User said GitHub is published. Verified `main` at `fc946483b6ef4bd47d6a8b5273b386dd89c2cfc8` (`Framework foundation`); delivered living specification, four application files, WatchUI owner, Display header, watch_ui header and component CMake registration match published Git blob hashes. Published legacy WatchApplication.h differs from delivered copy; it remains included by Application.h, and its actual published contents must be used for future compilation. No GitHub writes by assistant.
- Inspected current typed EventBus (64 records, 32 subscriptions, 16-per-pass, Main-owned registration and dispatch, 32-byte maximum value payload), hardware and service event definitions, Bluetooth GAP/status implementation, existing application policy and owner bridge. Identified queue/capture decisions in section 14.1. No source modifications, Stage 8.2 tests, or release performed in this preparation. Existing 8.1 host test claims retained as historical delivery record, not rerun here.
- Next: user selects Q-A/B/C and E-A/B/C; implement only approved 8.2 scope against verified current published source. Update this document with actual source/test evidence on delivery.

### 2026-12-04 — Stage 8.2 hybrid event system delivered

- **Actual starting checkout:** `main`, `fc946483b6ef4bd47d6a8b5273b386dd89c2cfc8` (`Framework foundation`). Published Stage 8.1 changed source/build/docs verified against Git blob hashes. The previously delivered user-acceptance handover update is incorporated, not silently discarded. User approved Q-B + E-B: 64 FIFO, 16 callbacks per pass, fixed replaceable status storage, hybrid core events/snapshots/producer notifications. No unrelated release or branch change.
- **New API:** `watch_ui/watch_ui/include/UIEvents.h`, `watch_ui::EventType`, `UIEvent` with typed value `payload`, `type()`, `get_if<T>()`, bridge receipt `received_at_us`; `watch_ui::events::subscribe`, `unsubscribe`, `is_subscribed`, `get_stats`. Mutation owner-only, read queries task-safe, no ISR use. Subscription mask initially empty, idempotent and invalid-type checked. Unsubscribe purges matching pending records; current component getters remain authoritative. Global `application::on_event(const UIEvent&)` runs in existing WatchUI task after initialization, even while display sleeps or headless. Return true marks consumption for future screen dispatch in 8.4; no LVGL cancellation yet (8.5). No message wake or other new default app behavior.
- **Queue/dispatch:** `EventQueue.h` fixed 64 FIFO and 9 separate latest-value slots (inbox, MeshCore state/data, GPS, motion status/orientation, battery, PowerService, display status). FIFO drops newest on full; preserves accepted observed order within FIFO only. Status/edge alternate, status round-robin, max 16 callbacks per owner pass including at most one synthetic subscribed Overflow notice. Subscribe at bridge observation time, unsubscribe clears matching pending records; no initial replay, upstream core backlog may arrive late. Stats cover accepted/delivered/coalesced, dropped_full, discard counts, upstream rejected_full and separate pointer overflow episodes, occupancy/high-watermark, suspension/observer status. No I/O/callback in critical sections. Notify only when optional work transitions empty to nonempty; use existing deadline/notification scheduling and no new periodic poll, heap allocation or task. Upstream hardware/queue loss and physical edge coalescence remain possible; recover current state/results, not invented edges.
- **Capture:** core EventBus adds `subscribe_all` consuming one existing registry slot (core remains 64/32/16, existing typed subscriptions intact), and `BluetoothLinkChanged` value type. WatchUI registers once from Main before Startup release, logs failure and exposes observer flag. Main reuses already-read battery, motion and PowerService cached snapshots for battery status, motion orientation/stationary/significant, confirmation and power revision hints. Existing button/touch/wrist/charger/MeshCore/GPS/system core events have one capture path. Owner publishes applied display transition records and coalescible revision hints. Raw coordinates in wake-only mode reflect actual primary-contact reports; no fabricated BOOT duration or gesture recognition yet. Bluetooth `notify_all()` compares logical connection generation, handle/accepting state, authentication and PIN availability under the existing data mutex; queues only non-sensitive flags through core, preserving existing consumers. No PIN value copied into event or logs, no additional Bluetooth polling; availability changes are not a guarantee of every GAP/passkey action. Existing protected getter may wait on the data mutex when explicitly used by application for current PIN. No change to pairing/bond/radio/protocol policy.
- **Staged compatibility/limitations:** Keep the existing 16-report mandatory touch/sequence snapshot bridge and user-owned `PolicyInput`/deadline/legacy synchronous `display_changed` hooks, rather than duplicate default wake actions from delayed/dropped core hints. Default policy remains loss-resistant, with no default optional subscriptions; use `on_event` for new optional notifications, edit `DisplayPolicy.cpp` for normal behavior. This is a staged engineering choice consistent with preserving input reconciliation; the full timer/policy/lifecycle migration is still pending. No new task or mandatory cadence; existing 100 ms awake tick retained until 8.3/8.6. Raw event callbacks may arrive after an accepted LVGL interaction because the core bus dispatches after Main's mandatory bridge; exclusive gesture arbitration and wake-contact choice still 8.5. Screen subscription union/lifecycle still 8.4. No wrist-wake hardware repair attempted; pre-existing issue remains. 
- **Safety:** Before optional dispatch, owner handles current shutdown snapshot; recheck current PowerService request between callbacks and yield to Main if the latest hold has not arrived yet. During hold, optional queue pending work is discarded and new subscribed work counted/discarded. Reconciliation on recovery if subscribed; no stale UI-queue replay. Keep exact transaction ack, prior applied-state restoration, pointer cancellation, panel/blank/full-frame/show, normal charger vs conservative external-power split. Legacy synchronous display-policy state hook remains during forced hold as in 8.1. No PowerService implementation, hardware rail settings, generated EEZ sources, SDK configuration, pinned dependencies, MeshCore protocol or storage schema modified.
- **Files added (4 source/build):** `watch_ui/watch_ui/EventBridge.cpp`, `EventBridge.h`, `EventQueue.h`, `include/UIEvents.h` (last three relative to component). **Modified (10 source/build):** `core/EventBus/EventBus.cpp`, `core/EventBus/include/EventBus.h`, `core/EventBus/include/Events.h`, `core/EventBus/include/events/HardwareEvents.h`; `hardware/Bluetooth/BluetoothTransport.cpp`, `hardware/Bluetooth/CMakeLists.txt`; `watch_ui/application/Application.cpp`, `Application.h`; `watch_ui/watch_ui/watch_ui.cpp`, `CMakeLists.txt`. No deletions. The published legacy `WatchApplication.h` was used for external testing, not overwritten in delivery. Public WatchUI EventBus include dependency and private Bluetooth EventBus dependency are intentional. Existing application source registration unchanged.
- **Resource impact:** Host GCC measured 32-byte `UIEvent`, `sizeof(Queue)=2472` bytes including 64 FIFO + 9 status records (2336 bytes record storage), mask/counters/bookkeeping. Core record remains compile-time bounded by its original 32-byte assertion; registry unchanged. Host sizes are not native measurements; additional snapshot comparison locals and bridge functions add bounded overhead. Real target RAM, stack watermarks, event latency, simultaneous-task behavior, power and actual automatic light-sleep residency unmeasured.
- **Regression actually run:** Strict host GCC C++17 `-Wall -Wextra -Werror -pedantic` compiled actual EventBus, EventBridge, WatchUI owner and application translation units with published component headers verified by Git hashes and external SDK/LVGL/panel mocks. ASan/UBSan: fixed-queue tests **180,247 checks**, including 50,000 randomized FIFO model operations, separate coalescing slots, wrap/full/drop-newest, unsubscribe/recovery/fairness; core/bridge tests **1,017 checks**, including typed subscriber coexistence, wrong owner, callback unsubscribe/reentrant enqueue, dispatch budget, battery/motion/power snapshots, both queues' loss counters and shutdown/recovery; actual default-owner integration **17 checkpoints / 386 checks** (startup, sleep, touch wake/held/release, USB hold/disconnect, BOOT/POWER, exact shutdown restoration); independent application actual owner **8 checkpoints / 216 checks** (dark boot, unsubscribed GPS no wake, subscribed message while asleep, explicit wake/sleep, no implicit timeout, display transitions, hold/recovery); extracted actual Bluetooth `notify_all()` **11 assertions**, simulated logical link/availability/authentication and existing callbacks, not full NimBLE compilation. Stub CMake source registration passed: 9 unique WatchUI sources, public EventBus dependency; 3 unchanged Bluetooth sources, private EventBus dependency. Earlier strict host fixture syntax/initial-mode assumptions corrected before passing results. Assertion counts include repeated checks, not independent test counts. No external test harness or verification build mode shipped.
- **Documentation:** Added [Events](watch_ui/Events.md) and [BluetoothEvents](watch_ui/BluetoothEvents.md); updated core EventBus reference, application/WatchUI/EEZ guides, architecture/tasks, roadmap/decisions/development/validation, PowerService integration and documentation indexes. This document contains the native 8.1 evidence and current 8.2 implementation/test details. No false claim of physical verification.
- **Delivery:** `meshcoreWatchUltraV2_8.2_source_files.zip` complete repository-relative source and docs. Extract into `fc94648` checkout, preserving overlapping local work first. No Git patch or deletions. Run `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`; do not erase NVS or format SD. No GitHub writes, release/version change or publication by assistant.
- **Acceptance/publication:** Host checks passed; native ESP-IDF 6.1.1 toolchain not available in this environment, full BLE/GAP build and target behavior remain pending. User may accept on ordinary build/startup and usual watch use; earlier deferred physical tests not required again. After user acceptance/publication, verify published commit, then resolve 8.3 timer ownership/IDs/capacity errors, eligibility defaults/restart/duplicate handling and generated `ui_tick()` scheduling. Do not prematurely implement later screen/gesture choices.

### 2026-12-04 — Stage 8.2 native startup and publication verified; 8.3 design checkpoint

- User provided Stage 8.2 ESP-IDF v6.1.1 boot log: app version `fc94648-dirty`, app compile 09:01:01, bootloader compile 09:01:23, ELF SHA prefix `49f59b43a`. LVGL initialized with 41,000-byte PSRAM buffer, display awake at 2,852 ms, MeshCore ready at 3,902 ms with LoRa/BLE initialized and 263 contacts / 2 channels loaded, motion sensor ready at 8,082 ms and virtual sensors 67/52 enabled. Serial link disconnected/reconnected; next observed log at 312,392 ms without another boot sequence. Native build/startup and log continuity evidenced; not proof of every event callback, physical wake source, BLE exchange or actual low-power residency. Wrist wake remains the previously reported issue.
- Observed free internal RAM before BLE 240,931 B (8.1: 243,459 B; −2,528 B), after BLE 196,243 B (8.1: 199,191 B; −2,948 B), largest block after BLE 122,880 B (8.1: 126,976 B); free PSRAM after BLE unchanged 7,676,328 B. These are startup snapshot differences, not an isolated queue-size or power measurement.
- User stated GitHub updated and requested Stage 8.3. Verified `main` commit `c972ea3e4637a87b92d1f23effc60aa5506bba48`, message `Event system`. Published recovery document, WatchUI owner and application hook source hashes match the delivered 8.2 overlay. Read actual published `DisplayPolicy.cpp`: user has set `Settings desired{5000, 40, true, true}`. Preserve this local policy (5 seconds) over the historical 10-second migration default throughout 8.3 and later work. No assumption of publication of a new release.
- Read published EEZ `ui.c`/`screens.c`: generated `ui_tick()` delegates to current screen; all three current screen tick functions are empty. This supports proposal G-B. Record timer-owner/ID contract and generated refresh options in section 14.2; approval remains pending. No new firmware code, compilation or host tests for 8.3 yet.

### 2026-12-04 — Stage 8.3 implementation and host regression

- **Baseline:** published `main` commit `c972ea3e4637a87b92d1f23effc60aa5506bba48` (`Event system`). Used complete files from the previously delivered archives and matched changed baseline files and affected reference docs by Git blob hashes against the published tree. The user-published application already had a 5,000 ms timeout; retained it. The prior 8.2 target log and measured memory differences are recorded above. User explicitly selected B for both outstanding choices, T-B + G-B.
- **New timer implementation:** `watch_ui/watch_ui/include/Timer.h` exposes global `TimerId=uint16_t`, `TimerMode::{Always,DisplayAwake,ScreenVisible}`, `timer::{start,stop,restart,is_running}`, capacity 32. The private `TimerPool.h` and `TimerManager.h/.cpp` use static owner identities and a fixed array. The global owner dispatches to `application::on_timer(id)`. Screen owners and visibility eligibility are supported/tested in the private pool; the public owner-bound screen interface and actual screen visibility are 8.4. `ScreenVisible` is rejected for the global owner. Start replaces matching ID, including in a full pool; new ID in full pool returns `ESP_ERR_NO_MEM`; zero/invalid mode returns invalid argument; unknown stop/restart returns not found; owner-only admission. One-shots free before dispatch; repeat schedules from delivery time. Due bits captured once per owner pass and invalidated by mutation, no catch-up. At most 32 callbacks per pass. Registry is in-memory only.
- **Integration:** Application inactivity uses global timer ID 0, registered only while awake on battery without accepted held pointer. Retains the last-valid normal charger indication, 5 s timeout, brightness 40, wrist-only wake, key/touch activity, USB hold and disconnect reset. Settings changes recompute remaining interval relative to last activity; immediate sleep if already expired. The compatibility setter signals the existing owner for deferred application; no private application deadline. Pool exhaustion logs and leaves display awake until a later policy rearm succeeds; reserve ID 0 for existing policy. Default app still uses loss-resistant snapshot reconciliation; no automatic framework wake/timeout. Removed active `application::tick()` and `next_policy_deadline_us()` hooks. Legacy uncompiled `WatchApplication.cpp` remains harmless; no deletion required.
- **Generated refresh:** no fixed 100 ms tick; `ui_tick()` during blank wake, before render following delivered events/timers or meaningful mandatory input/held-pointer work. `eez::request_refresh()` queues a coalesced owner-only refresh; asleep requests wait for wake; requests made during generated refresh coalesce. EventBridge dispatch now returns whether callbacks ran. No generated source or LVGL timer/animation/pointer deadline changes. LVGL itself may still schedule periodic work; no claim that CPU wakes are completely eliminated. Initial `PolicyInput` still reconciles on owner passes, without a dedicated periodic deadline. Screen transitions and widget/gesture arbitration remain later stages.
- **Safety:** All normal timer callbacks suspend during exact-transaction PowerService UI hold, regardless of eligibility mode. Recheck current suspension between callbacks. Resume eligible registered timers with full intervals, no stale expiration replay; Always rearm on release of hold, DisplayAwake after successful show. The legacy synchronous display-state hook can mutate timer registry while suspended, no normal timer callbacks run during hold. Always timers may run headless after successful application initialization, like subscribed events. Keep blank wake, full-frame show, sleep order, shutdown acknowledgements and recovery. No new task, heap queue allocation, dependencies, NVS schema, hardware driver, EEZ design/generated files or SDK configuration change.
- **Files added (4 source/build):** `watch_ui/watch_ui/include/Timer.h`, `watch_ui/watch_ui/TimerPool.h`, `TimerManager.h`, `TimerManager.cpp` (last two relative to WatchUI component). **Modified (9 source/build):** `watch_ui/application/Application.cpp`, `Application.h`, `DisplayPolicy.cpp`; `watch_ui/watch_ui/watch_ui.cpp`, `EventBridge.cpp`, `EventBridge.h`, `CMakeLists.txt`, `include/watch_ui.h`, `include/WatchApplication.h`. No deletion. Documentation added `docs/watch_ui/Timers.md`; refreshed application/EEZ/WatchUI/events, architecture/tasks/roadmap/decisions/development/validation, PowerService and indexes including this living record.
- **Resources:** host GCC `sizeof(timer_detail::Pool)=784` bytes for 32 records and bookkeeping, excluding global owner and other small integration state. Static array; no dynamic timer allocation or extra task. Native RAM/stack watermarks, scheduling latency, simultaneous task behavior, actual sleep current and residency not measured. Current LVGL/held-pointer rendering deadlines remain.
- **Regression actually run:** strict GCC C++17 `-Wall -Wextra -Werror -pedantic` compiled actual WatchUI owner, TimerManager, EventBridge, application, DisplayPolicy and EventBus translation units against external SDK/LVGL/peripheral mocks (including exact unchanged BHI260AP/LvglPort headers from earlier archives and matching interface declarations for other used headers). ASan/UBSan: timer pool **161,418 checks**, including 50,000 randomized independent model operations, all slots/full replacement, owner separation, cancellation/restart while dispatching, eligibility/visibility, no catch-up, interval bounds; actual owner with default application **23 wait checkpoints / 175 checks** (5 s timeout, held touch, wake contact, keys, mock wrist event, USB/invalid sample, settings shortening, exact shutdown recovery); independent application actual owner **16 checkpoints / 131 checks** (dark boot, Always timers asleep, DisplayAwake suspended/rearmed, expired one-shot, event-triggered wake/sleep, explicit/recursive refresh, no generated refresh for LVGL-only deadlines, shutdown/recovery). These are host/mocked checks, not physical wrist detection or native SDK tests. CMake script with stub `idf_component_register` passed 10 unique sources, timer manager included, legacy hook excluded, EventBus dependency retained. Corrected initial test-fixture switch scope and CMake policy setup before successful runs. No production test harnesses or test-only modes included.
- **Delivery / acceptance:** `meshcoreWatchUltraV2_8.3_source_files.zip` complete repository-relative changed/new files. Extract into `c972ea3` checkout, preserve overlapping user edits first; no deletions, no Git patch. Run `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`; no NVS erase or SD formatting. ESP-IDF toolchain unavailable in host environment; native build/startup and target validation pending. Earlier physical tests remain deferred as agreed. No GitHub writes, release/version change or publication by assistant. Next after acceptance and user publication: verify actual published commit, resolve 8.4 EEZ/native navigation observation, lifecycle ordering/visibility/owner-bound timer and subscription integration before implementing. Wrist wake remains known issue for 8.5.

### 2026-12-04 — Stage 8.3 native startup and publication verified; 8.4 preparation

- User provided native ESP-IDF 6.1.1 boot log for `c972ea3-dirty`, build Dec 4 2026 09:42:31, ELF SHA prefix `ce866d1ab`. Firmware startup, WatchUI/LVGL 9.5.0 (41,000-byte draw buffer), display awake at 2,833 ms/40% brightness, SD dataset 265 contacts/2 channels, LoRa and BLE readiness at 3,923 ms, motion sensor initialization and virtual sensors 67/52 at 8,043 ms are evidenced. No crash/error visible in supplied excerpt. This is native build/startup evidence, not proof of every timer, input, BLE connection, RF transfer, physical inactivity timeout or measured sleep residency.
- Native free internal RAM before BLE 240,147 B (8.2: 240,931 B), after BLE 195,459 B (8.2: 196,243 B), both down 784 B, consistent with host pool measurement. Largest after BLE block remains 122,880 B; free PSRAM after BLE remains 7,676,328 B. No causal attribution beyond the observed comparison; target stack watermarks, timing and physical power not measured.
- User said GitHub updated and requested 8.4. Verified `main` at `4adefb45bb7cd33806073632fb22b7a72d3dd62e` (`Application timers`). Published handover blob `0cc813343da13e73297d04281c70b34f102fc31f` matches the delivered 8.3 archive exactly; WatchUI owner, Application.cpp, DisplayPolicy.cpp, TimerManager.cpp and EventBridge.cpp also match the published blob IDs. Stage 8.3 user-published and accepted for continuation, with physical checks unverified. Retain the pre-existing wrist-wake issue.
- Read actual generated `ui.c`/`screens.h`, application, TimerManager/Timer API, EventBridge and open decision register. Current export has three screens; private generated currentScreen index, same-TU startup call and 200 ms animated load. Current TimerManager already has an internal visible-owner context parameter; public API is global only. Current bridge dispatches global handler and uses a global subscription set; no screen routing yet. Section 14.3 records proposals N-A/N-B and S-A/S-B. No 8.4 code changes or tests yet; no new publication by assistant. Next: user decision, then implement approved 8.4 and update this file in complete source overlay.

### 2026-12-04 — Stage 8.4 screen management delivered

- **Actual starting checkout:** `main`, `4adefb45bb7cd33806073632fb22b7a72d3dd62e` (`Application timers`). Active owner/application/timer/event source and relevant reference docs matched published Git blob hashes. Previous native 8.3 startup and RAM measurements are recorded above. User approved **N-B + S-B** by replying B. Preserve the approved seven-increment order and the actual user-published 5 s timeout.
- **Gateway and registration:** `Screen.h`, `Navigation.h`, `ScreenManager.h/.cpp` implement owner-only static registration with explicit generated ID, LVGL object and instance. Registry size derived from generated ID range. Every registered instance initialized once after application init closes registration, then selected screen enters. Valid generated screens can still be selected without a class for EEZ-native compatibility (no callbacks). Validate mapping/duplicate registrations; discover generated initial target from LVGL loading/active screen getter, not a hardcoded Main choice. Source-local CMake compile definition renames only generated `ui.c` loader to `watch_ui_generated_loadScreen`; normal C `loadScreen()` entry and C++ `navigation::show()` both defer to latest-wins selection gateway. Original function maintains private generated currentScreen index and 200 ms fade. Existing `ui_init()` same-TU startup call preserved; future exports with new same-TU direct navigation need review. Direct raw LVGL loads unsupported, unexpected active/loading state faults rather than pretending synchronization.
- **Lifecycle and transition:** selected ID and visible ID separate, old exit/new enter even asleep; same ID no-op. No wake/sleep callbacks just because of awake navigation. on_wake runs before blank rendering; on_sleep runs before ordinary sleep or forced suspension of awake panel. Serialized generated fades; logical selection may change during an old fade, routing stays disabled until selected target is loaded. On asleep selection the actual generated load/index update waits until rendering resumes. Completion observed via LV_EVENT_SCREEN_LOADED outside callback, with 2 s guard per generated fade (routine engineering safety choice, faults on timeout). Complete outstanding fades while blank on wake and refresh selected frame successfully before show. Preserve 200 ms fade for ordinary awake navigation. Schedule new LVGL work immediately if a fade is queued after timer handler. Cancel/disable pointer interaction during transition and suppress held contact until release on completion; full gesture arbitration remains 8.5. Fault clears visible routing and pending navigation; no fabricated normal lifecycle completion. If shutdown becomes pending during blank wake, abort show and return to sleep. Shutdown cancels pending navigation, holds timers/events, restores retained selection/prior applied power and acknowledges exact transaction.
- **Timers and subscriptions:** owner-bound `Screen::start_timer/stop_timer/restart_timer/is_timer_running`, default ScreenVisible for screen methods (global default remains DisplayAwake). The same 32 slots, no second pool; inactive screen Always/DisplayAwake timers follow existing eligibility semantics. `Screen::subscribe/unsubscribe/is_subscribed` masks persist across inactivity/sleep; producer union is global plus loaded visible screen. Byte-sized per-record recipient bits, purge only departed recipient, preserve independent global deliveries and status coalescence. Recheck in-flight screen recipient after global callback including unsubscribe/re-add; pending different navigation prevents further old-screen event routing. Up to 16 total handler invocations per pass (reserve two before popping another record; a global-only batch may stop after 15). `Stats.delivered` counts delivered records, not separate callbacks. No stale screen recipient at UI bridge enqueue is transferred to a different screen; upstream core events still have dispatch-time semantics. Screen pointers remain owner-only; no changes to underlying EventBus, hardware, pairing security, dependencies/pins, NVS schema or generated EEZ files. Work-triggered refresh extended to navigation; no new periodic tick/task. Static Main/Charging/Pairing classes with empty init methods integrate the current export without inventing charging/pairing/content behavior. Existing DisplayPolicy.cpp unchanged.
- **Files added (10):** `watch_ui/watch_ui/ScreenManager.h`, `ScreenManager.cpp`, `include/Screen.h`, `include/Navigation.h` (last paths relative to component), six Main/Charging/Pairing `.h/.cpp` files under `watch_ui/application/screens/`. **Modified source/build (11):** application `Application.cpp`, `Application.h`, `sources.cmake`; WatchUI `CMakeLists.txt`, `watch_ui.cpp`, `EventBridge.cpp`, `EventBridge.h`, `EventQueue.h`, `TimerManager.cpp`, `include/Timer.h`, `include/UIEvents.h`. (21 source/build files total.) No deletion. Public header dependency exposure changes existing LvglPort dependency from private to public; no new library. Docs added `docs/watch_ui/Screens.md`, refreshed current WatchUI/EEZ/Events/Timers/application/architecture/task/roadmap/development/PowerService/index/validation/decision references and this record.
- **Resources:** Host GCC measured queue 2,552 B vs 2,472 B baseline (+80 B), UIEvent unchanged 32 B, three-screen static registry 144 B, shared timer pool unchanged 784 B. Additional small state and ordinary LVGL event callback registration allocations not included; target ABI, stack, timing and current unmeasured. No heap-backed screen registry, extra task or timer pool.
- **Regression actually run:** GCC C++17 `-Wall -Wextra -Werror -pedantic`, UBSan integration runs against external task, peripheral and LVGL mocks; used actual active WatchUI, screen/timer/event sources and default application, plus published generated ui.c logic compiled as C with symbol rename. Checked LVGL v9.5.0 upstream screen/animation source for getter and completion order. Queue test **159,542 checks / 50,000 independent randomized model operations** plus coalescence, independent unsubscribe/recipient purge and overflow. Actual custom owner **264 checks / 13 scenario stages**, 6 generated loads, 3 successful shows, 28 global and 22 screen callbacks; lifecycle, native/C++ entry, asleep selection, rapid serialized fades, shared timers, global consumption/unsubscribe/re-add, 16 combined callback budget and exact shutdown recovery. Actual default owner **35 checks / 4 stages**, 5 s inactivity, BOOT wake, USB stay-awake/disconnect. Stalled initial fade **15 checks**, timeout fault and zero shows. Stub CMake build registered 14 source entries and compiled with rename on generated ui.c alone, old hook excluded. Corrected mock signature/fixture timing/unused helper warnings during testing and explicitly rescheduled fades created after LVGL timer service. All reported final runs passed; no real target LVGL animation, actual ESP-IDF linker/build or physical measurements tested here. No production test harnesses or test-only modes.
- **Delivery / acceptance:** `meshcoreWatchUltraV2_8.4_source_files.zip` complete changed/new repository-relative files. Extract into `4adefb4` checkout, preserve overlapping user changes first. No deletions, no Git patch, no NVS/SD erasure. `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`. Target build/startup, actual EEZ integration/fades, screen/timer behavior and RAM/power acceptance pending. Earlier physical checks deferred; no GitHub writes, release/version change or publication by assistant. Next after acceptance and user publication: verify current commit, resolve 8.5 input/gesture decisions, investigate known wrist-wake issue without inventing detections.

### 2026-12-04 — Stage 8.4 native evidence and Stage 8.5 preparation

- User-provided boot log: ESP-IDF 6.1.1, application `4adefb4-dirty`, build 12:49:46, bootloader compile 12:50:10, ELF prefix `13eab1422`. Native compilation/flashing/startup evidenced; Startup barrier 2213 ms; display awake at 2683 ms; LVGL 9.5.0, 41,000-byte draw buffer; MeshCore task ready 3943 ms, SD loaded 274 contacts/2 channels, SX1262 and BLE initialized, BHI260AP ready 7953 ms, virtual sensors 67 and 52 enabled. After USB monitor reconnect, normal charger indication at 71453 ms and display awake at 71733 ms. No restart visible; serial interruption is not itself proof of a fault. No physical optical measurement or individual screen navigation/lifecycle evidence in this log.
- Native RAM observations (bytes): before BLE 239539 vs 240147 in 8.3 (-608); after BLE 194851 vs 195459 (-608); largest post-BLE block 122880 unchanged; free PSRAM 7676232 vs 7676328 (-96). These are observed whole-system differences, not isolated allocation attribution. Startup barrier to display awake 470 ms vs 620 ms in 8.3 (150 ms shorter in these two logs, not a benchmark). Actual power/current and screen behavior not independently measured.
- User says GitHub updated and requests 8.5. Verified `main` at `c0c1ae1879ff8995c8f9166d8b2aca3740eef36c` (`Screen management`); published recovery document blob `7175cf56fed6ca1055a84423a6dcea1b84bd3626` matches the 8.4 delivery archive byte-for-byte via Git blob hash. Record 8.4 as user-published and native-startup verified, not as full physical acceptance testing.
- Inspected current input producers, EventBridge, application DisplayPolicy, BHI driver and pinned Bosch sensor constants. Preserve the published 5 s inactivity default. Wrist wake not demonstrated; see section 14.4. No Stage 8.5 code changes, build or regression tests have been performed. Engineering proposal I-B/W-B/T-B awaits approval. User may upload this document, or include it with next approved source overlay. No GitHub writes, release or version changes by assistant.

### 2026-12-04 — Stage 8.5 input and gestures delivered

- **Actual starting checkout:** `main`, `c0c1ae1879ff8995c8f9166d8b2aca3740eef36c` (`Screen management`). User-published Stage 8.4 native evidence already recorded above. Verified published blob hashes against prior complete overlays for all changed existing source/reference files, including the three hardware reference docs from the prior documentation overlay. User approved **I-B + W-B + T-B**, original defaults (touch long 600 ms, double 300 ms, swipe 60 px, tolerance 15 px, BOOT long 600 ms) by replying `b`.
- **Input API:** new `Input.h`, included through `watch_ui.h`; owner-only `set_source_enabled`, compatibility offscreen scan request, `set_wake_touch_policy`, `configure_gestures`/getter, configurable BOOT threshold (0 disables derived timing), opt-in `set_wrist_diagnostics`, one-shot cached `log_wrist_status`. Touch master gate works while awake/asleep; wrist uses existing feature mailbox, independent of steps; Boot/Power only logical ordinary input gates, never physical wake/PMU cutoff or mandatory confirmation interlock. Source disabling purges queued disabled UI input. No automatic normal framework wake. The supplied DisplayPolicy retains the 5 s application timeout, 40% brightness, wake/USB behavior and safe Consume default; uses new wrist API. Gesture recognizers all disabled until explicitly enabled; native widget behavior remains available. No new default application navigation/actions or subscriptions.
- **Raw and gesture path:** `TouchTracker.h` and `GestureRecognizer.h` use primary-contact snapshots from the existing 16-report bridge; suppress duplicate core touch projection into the UI, preserve other core subscribers. Direct subscribed callbacks global first then eligible visible screen before each corresponding LVGL operation. Early true captures the whole contact; late true cancels remaining native interaction, cannot undo earlier actions. A deferred single tap is observational, cannot capture another contact. Raw press/move/release, TouchCancelled, Tap/DoubleTap/LongPress/Swipe, per-axis tolerance/dominant-axis release swipes; double window release-to-release strictly before expiry, delayed single only when both enabled; no repeat or synthetic replay. Context changes cancel recognition. Invalid/error report, counter discontinuity, overflow, navigation, touch disable, fault or shutdown cancels/reconciles. The departing screen may not get cancellation; reset in lifecycle. ForwardIfHeld only admits matching original still-held uncaptured contact verified at full-frame show then valid active scan; no completed waking-tap replay, stale transition press or reassignment of asleep raw screen recipient. Consume remains default. Raw callbacks possible asleep when scanning enabled; headless fault stops raw arbitration. Existing 33 ms LVGL held-pointer service remains. No public timer slots used for gesture deadlines.
- **BOOT and safety:** `BootClassifier.h` Main-only derives classification from known debounced snapshots, not fabricated initial or missing edges. One-shot threshold via existing Scheduler, verified release fallback if processing delayed, short on valid release below threshold. Threshold changes/unknown/gaps/shutdown cancel; zero disables. Append core `ButtonShortPressed` (BOOT) and separate `BootLongPressed`; project latter to UI `ButtonLongPressed{boot}` without changing the legacy core POWER long event or PowerService confirmation. Core raw button and PMU short/long events retained. No PMU policy or hardware driver modifications. Retain the mandatory policy snapshot/safety bridge; do not invoke ordinary raw/queued/timer callbacks during pending/held shutdown, and reseed touch after recovery. Restore prior applied display state. Any stale source/core observations still obey upstream dispatch-time/overflow limitations.
- **Bounded scheduling:** owner drains at most two touch reports per pass, retains remainder in original fixed buffer. Input priority, shared 16 event-callback budget (reserves context-cancel room when held), unchanged 64 asynchronous FIFO and 9 status slots, same 32 public timer slots. Routine choices: static owner-only recognizer/tracker and Main-only classifier, no extra task/heap queue/periodic recognizer poll, per-axis distance and release-to-release double window, core BOOT-long separation, source-local gate/filter, and separate direct-delivery stats. Raw timestamp is driver host report time; due gesture timestamp is dispatch time. Existing EEZ refresh driven by work and normal LVGL service. Native target timing/stack/RAM/power unmeasured; sustained input may delay optional FIFO events. Host sizes: UIEvent 32 B, core Event 16 B; queue 2,576 B (+24 B vs 8.4); Recognizer 48 B, TouchTracker 12 B, BootClassifier 24 B; plus small state/flags and cached wrist diagnostic snapshot, target ABI not inferred from host.
- **Wrist investigation:** reviewed actual driver and pinned Bosch header; ID 67 wrist tilt, ID 52 step, distinct ID 57 wake gesture not established as compatible replacement. Current policy uses cached wrist_sequence, not optional event alone. Added opt-in `Wrist` log of state/masks, generation, observed sequence/time, errors/FIFO/drop counts, explicit cached dump; no periodic sensor I/O. Use existing explicit `request_refresh()` if desired to distinguish pending FIFO from absence of observation. No hardware fix claimed: physical detection/IRQ/delivery cause unresolved. Keep diagnostics off by default. No firmware/ID/rate/IRQ changes or unapproved fallback. See `docs/watch_ui/Input.md`.
- **Files:** new `watch_ui/watch_ui/include/Input.h`, `GestureRecognizer.h`, `TouchTracker.h`, `BootClassifier.h` (last three at component root); changed `watch_ui.cpp`, `EventBridge.cpp/.h`, `EventQueue.h`, `ScreenManager.cpp/.h`, `include/UIEvents.h`, `include/watch_ui.h`, component `CMakeLists.txt` (existing Scheduler dependency), `application/Application.h`, `application/DisplayPolicy.cpp`, core `Events.h`, `events/HardwareEvents.h`. Generated/designer files, other drivers, timer pool, task count, third-party pins, SDK, stored data unchanged. No deletion. Updated input reference and affected docs plus this record.
- **Regression actually run:** GCC C++17 strict `-Wall -Wextra -Werror -pedantic` syntax compilation of 10 active C++ translation units (real WatchUI, bridge, screen/timer manager, app/screen sources and core EventBus against task/driver/LVGL interface mocks). UBSan host model tests **92,380 checks**, including **20,000 randomized BOOT holds**, gesture timing/cancellation/disabled mode, tracker discontinuity and disabled-source FIFO preservation. UBSan actual owner/core/bridge/timer/screen loop integration with deterministic task/peripheral/LVGL mocks: default app **295 checks** (2 native mock clicks, 5 shows, 4 sleeps), 5 s inactivity, safe consumed wake, ordinary touch, BOOT/POWER wake, USB and exact shutdown recovery; custom app **1,263 checks** (6 native mock clicks, 5 shows, 14 global/10 screen raw presses, 2 derived BOOT longs, 2 cancellations, maximum **16 callbacks/pass** with queued event burst). Includes single/double/long/swipe, global/screen capture, late swipe cancel, navigation cancellation, Consume and held forwarding, completed wake-tap not replayed through blank fade, touch and button gate, wrist/step independence, FIFO/bridge overflow and recovery. No real LVGL/ESP-IDF compilation, physical input timing or power measurement. Tests external to firmware; no production test harness/mode. No GitHub writes, release/version changes or publication.
- **Delivery / acceptance:** complete changed/new repository-relative source overlay `meshcoreWatchUltraV2_8.5_source_files.zip`. Preserve overlapping local edits; extract into `c0c1ae1` root, no required deletions, `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`. Do not erase NVS or format SD. Native build/startup and physical behavior pending; prior user-deferred physical tests not a new compulsory campaign. Next after ordinary operation/user publication: verify current commit and resolve any remaining Stage 8.6 settings/application-policy choices. Wrist diagnostics are optional, not a gate or proof of fix.

### 2026-12-04 — Stage 8.5 native evidence and approved wrist initialization correction (historical; superseded below)

- **Baseline:** GitHub `main` rechecked at `c0c1ae1879ff8995c8f9166d8b2aca3740eef36c` (`Screen management`), BHI260AP.cpp blob `3c118b4c049f745b56c5c8dd81b5b5eecb45d123` matched original archive byte-for-byte. The correction is a supplemental overlay on the unpublished 8.5 delivery, not a new increment or release. The user authorized implementation after the controlled FIFO refresh test. No GitHub writes.
- **Native 8.5 evidence:** ESP-IDF 6.1.1, `c0c1ae1-dirty`, compile 13:39:01, SHA prefix `ba00916b7`, startup display awake 2685 ms, MeshCore ready 3955 ms, 278 contacts/two channels, LoRa and BLE ready, BHI ready 8265 ms; sensor 67 and 52 enabled, supported mask `0xff`, requested/active `0x3`. Missing `Input.h` in temporary diagnostic Application.cpp was fixed by the user. RAM before/after BLE 239123/194435 B (both -416 B vs 8.4), largest after 118784 B (116 KiB), PSRAM 7676232 B unchanged. This log does not establish physical gesture acceptance or measured sleep current.
- **Physical diagnosis:** With original matrix, four real wrist records arrived automatically following a manual refresh (both explicit refreshes completed ESP_OK); user reported detection on lowering rather than raising the arm. Rotating watch 180 degrees corrected the direction. User tested identity matrix and reported success, then reported wake failure after removing diagnostic Application.cpp changes. Diagnostics alone did not restore wake. With automatic explicit FIFO refresh at 22215 ms, wrist count advanced to 1 at 22245 ms, refresh 1 completed ESP_OK at 24725 ms, subsequent automatic counts 2/3 at 27725/38955 ms; user reported display wakes disconnected. No sensor error, malformed report, overflow or dropped event was observed. This supports a startup FIFO/IRQ service issue but does not prove exact cause or that an immediate refresh is sufficient. Orientation accuracy of other IMU features remains unverified.
- **Correction:** Retain Bosch Klio firmware, wrist ID 67/step ID 52, interrupt mask, 1 Hz configurations, original power/ownership model; apply identity matrix to physical accelerometer and gyro, with corrected explanatory comment. On each successful wrist enable queue an internal first FIFO service in Main, even with GPIO8 low and no application request. Reuse normal `drain()` and GPIO high/low handling, rearm when low, avoid arming asserted pin. If pending FIFO flags remain, use the existing bounded service cadence (1 ms when low, 20 ms while high) up to existing 2 s refresh budget; normal stuck-high/error handling preserved. Timeout warns and ends internal refresh, ordinary IRQ service continues. Disable, power-down and fault cleanup cancel the startup state; re-enable/restart primes again. Public refresh tokens/status unchanged; an explicit refresh shares service. Actual wrist records only, no synthetic event. No new task, public timer, permanent polling, firmware change, dependencies or application code. One info message on successful internal service (not proof of physical IRQ). The choice to retry bounded pending FIFO is routine implementation detail to match existing explicit refresh behavior. Added bool/deadline state; actual ESP RAM/current unmeasured.
- **Regression actually run:** GCC C++17 `-Wall -Wextra -Werror -pedantic`, UBSan, external fixture including actual changed BHI260AP.cpp and original public header, mocked Bosch/ESP/GPIO/scheduler. **37,095 checks passed**, many repeated idle and timeout assertions (not independent hardware trials). Checked actual discovery matrix for both physical sensors; startup prime on low GPIO with no app refresh; normal automatic wrist callback and cached counter; no fabricated detection; high pin remains masked until low; step-only/unsupported wrist; disable/re-enable; shared explicit refresh token; low-pin pending retry, bounded timeout, cancel and power-down/restart; independent one-shot accel acquisition; FIFO/config/IRQ-arm failure cleanup. No native ESP-IDF or actual Bosch firmware/interrupt tests executed for the correction. No test harness in delivery.
- **Delivery:** `meshcoreWatchUltraV2_8.5_wrist_fix_source_files.zip` includes only the complete changed driver and updated docs. No Application.cpp included, preserving user changes. Remove temporary BOOT subscription/handler, diagnostic timers 99/100 and manual/automatic request_refresh calls; optional `set_wrist_diagnostics` can stay off. `idf.py build`, `idf.py flash monitor`; no clean/reconfigure required for this source-only correction. Expect `BHI260AP: Initial wrist FIFO service complete; wrist=0` or actual observed nonzero count. Verify several fresh boots and on-battery sleep/wake without temporary application refresh; if failure, capture startup/wrist logs and investigate timing/IRQ, do not claim fix. No release/version change/publish by assistant.

### 2026-12-04 — Stage 8.5 FIFO interrupt correction and cleanup

- **Evidence:** user reported wake still failed after installing the post-enable startup FIFO workaround. Compared the original V1 driver and power management in `zebbel/meshcoreWatchUltra` at `b84ace40bbb1e9bcd225bf678ce10c97ba67bff1`: V1 uses both FIFO IRQs, standard BHI260AP firmware, no remap, EXT1 and a 1 s recovery poll. V2 test changed only the interrupt mask to enable non-wake FIFO IRQs, retaining identity orientation and the startup workaround. User reported `now it works`. This does not yet verify operation without the workaround or establish actual FIFO routing.
- **Approved cleanup:** remove all startup-prime state/logic, retain identity mapping and both FIFO IRQs; keep status/debug masked. Correct ready log. Reuse original published ready loop, explicit refresh, boot drain and GPIO rearm without changes. No firmware, feature ID/rate, application, task, public API, polling, release or generated-source changes. Non-wake FIFO interrupts may increase CPU wakes even with wrist disabled; actual power cost and other IMU axes not verified.
- **Regression actually run:** Exact normalized comparison against published driver blob `3c118b4c049f745b56c5c8dd81b5b5eecb45d123` passed: only interrupt mask/comment, orientation/comment and ready log differ. Extracted actual `ready_pass()` compiled with GCC C++17 strict warnings and UBSan using mocked helper interfaces; 12 scenarios passed, including 1,000 idle iterations, IRQ/level service, rearm, asserted-pin handling, explicit refresh and timeout, steps-only, power-down, raw pending and helper failures. This is a focused host control-flow test, not a full driver or ESP-IDF build or physical IRQ test.
- **Delivery:** `meshcoreWatchUltraV2_8.5_wrist_cleanup_source_files.zip` is a complete replacement for the earlier supplemental wrist-fix overlay on Stage 8.5. No Application.cpp included. Remove temporary diagnostic refresh/timers 99/100; keep original `on_timer` policy dispatch. Build/flash, verify startup log and battery wrist wake across fresh boots. Test step counting separately. Native build and physical acceptance of the cleanup pending. No GitHub writes.

### 2026-12-04 — Stage 8.5 acceptance and publication; Stage 8.6 initial application delivered

- **Published baseline:** user confirmed battery wrist wake works on the cleanup with no BOOT/manual FIFO service. Cleanup native log: ESP-IDF 6.1.1, `c0c1ae1-dirty`, build 17:07:14, ELF `7cd4ee6f7`, Startup barrier 2205 ms, display awake 2665 ms, MeshCore ready 4015 ms, SD 284 contacts/two channels, LoRa/BLE ready. BHI ready 7915 ms; both FIFO IRQs enabled, IDs 67/52 active at 7925 ms. Internal free after BLE 194435 B, largest 118784 B, PSRAM 7676232 B. No reported sensor errors. User said GitHub updated and requested 8.6. Verified actual `main` commit `d7adbf3cecc1c88067eb7e8ba38bf52e7fca3247` (`Input and gestures`); all changed existing source/reference files checked against published blob hashes. Published Application.cpp retained three unused diagnostic includes but no diagnostic timer/subscription/refresh or enabled logging. Record 8.5 functional wrist acceptance and user publication; no claim of measured current, step/other IMU axis accuracy or extended physical gesture testing.
- **Stage 8.6 scope (approved 19B/21B):** keep static Main, Charging, Pairing classes, designer content and previously selected wake screen; no new content, pairing/charging page switching, message wake, storage schema or generated edits. Preserve 5,000 ms inactivity, 40% brightness, BOOT/POWER/confirmation, touch/wrist wake, USB hold and disconnect reset, held-pointer protection, Consume default, independent step feature and shutdown interlocks. The actual existing screen class files are already user-owned and remain unchanged.
- **Application boundary:** remove the transitional required `application::PolicyInput`, `update_policy` and `display_changed` hooks. Add generic optional owner-only `input::Activity`/`set_activity_handler`/`request_activity_update` and `display::set_transition_handler`. Register private default policy callbacks in `application/DisplayPolicy.cpp`; the framework no longer includes `application/Application.h` or calls its private policy. Keep exactly three application entry points (`init`, `on_event`, `on_timer`) in framework `WatchApplication.h`. The existing loss-resistant snapshot sequencing and synchronous applied transition ordering are retained, not replaced by optional/droppable events. Normal activity delivery occurs on existing owner passes after input/event processing and before timers, including initial charger seed; no replay, periodic callback deadline or extra queue. Null unregisters. Transition observer sees applied changes outside locks, including shutdown/fault; commands remain interlocked. Preserve safety, raw-event budget and lifecycle/timer order. The callback registrations add two static function pointers (8 B on expected 32-bit target; native RAM not measured), no new heap, tasks or timers. `request_activity_update` replaces the application's dependency on private `notify_owner` and sends one existing owner notification on a settings edit. These are routine migration choices to retain the approved loss-resistant behavior; not a new polling or wake policy.
- **Settings:** move existing public `watch_ui::Settings/get_settings/set_settings` declarations to user-owned `application/include/WatchSettings.h` and expose via existing umbrella header, preserving field layout and legacy value-initializer defaults (10000, 40, true, true); actual supplied startup settings remain explicitly 5000, 40, true, true in DisplayPolicy.cpp. Validation and deferred apply remain in application. No production NVS reads/writes; separate namespace/version/commit example in ApplicationDevelopment.md is documentation only, not a chosen storage format. A replacement application need not link the default policy; keep compatibility header if old callers use it. The obsolete uncompiled `WatchApplication.cpp` becomes a comment-only migration notice; no deletion. No mandatory tick exists (removed in 8.3). Existing generated and screen sources, BHI driver, hardware/service code, timer and event pool sizes, SDK and dependencies unchanged.
- **Regression actually run:** GCC C++17 strict `-Wall -Wextra -Werror -pedantic` and UBSan, external single-thread deterministic FreeRTOS/task, panel, LVGL and cached peripheral mocks. Compiled and linked actual WatchUI owner, EventBridge, TimerManager, ScreenManager, core EventBus, default Application/DisplayPolicy and all three screen sources. Default integration **1,071 assertions / 211 wait checkpoints**, 9 shows, 9 sleeps, 1 mock native click. Same behavioral suite on published baseline **1,068 assertions / 211 waits**, same shows/sleeps/clicks (three new owner-validation checks in 8.6). Verified 5 s timeout, wrist-only awake semantics, consumed wake touch, held pointer prevents timeout, BOOT/POWER wake, USB/invalid sample retention, disconnect interval, correlated shutdown suspend/recovery, owner-only deferred settings, invalid values, shorter timeout/brightness and wrist disable while steps remain active. Replacement application with no default DisplayPolicy linked **196 assertions / 17 waits**, 3 shows, 3 sleeps, 5 activity callbacks, 6 transition callbacks: dark boot despite physical/USB changes, Always timer asleep, register/unregister observers, explicit wrist and message-triggered display requests, no implicit inactivity or charger policy, shutdown interlock and exact recovery ack. Stub CMake registration verified 14 unique sources (including unchanged generated list), application public header path, old source excluded, existing dependencies. Documentation-only NVS example strict syntax check passed against the inspected public API declarations (no flash access). These are host/mocked tests, not actual LVGL/ESP-IDF or measured power/latency tests. External harness only; no production test modes or files shipped.
- **Delivery / acceptance:** `meshcoreWatchUltraV2_8.6_source_files.zip` contains complete changed/new repository-relative source and reference docs. Preserve overlapping local edits; extract into verified `d7adbf3` checkout. Run `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`. No deletion, NVS erase, SD format, version increment, commit, push or release by assistant. Native startup and physical wake after migration pending. Next: 8.7 integrated documentation/regression after acceptance/publication. No changes to the now-working sensor for power until Stage 9.

### 2026-12-04 — Stage 8.6 acceptance and Stage 8.7 closeout

- **Published checkout:** `main`, `4344224b1d76176d501568650ba50fbcbdb2ebf3` (`Initial application`). User reported "it functions everything" after the Stage 8.6 native log and functional checks. ESP-IDF 6.1.1, application `d7adbf3-dirty`, compile 18:03:53, bootloader 18:04:22, ELF prefix `1d94d8af8`; Startup barrier 2205 ms, display awake 2675 ms, MeshCore ready 4035 ms, BHI ready 8325 ms, both FIFO IRQs enabled, IDs 67/52 active, 288 contacts/two channels. After BLE internal free 194887 B (observed +452 B from 8.5), largest block 122880 B (+4096 B), PSRAM 7676232 B unchanged; before BLE 239107 B (-16 B). User accepted normal operation; these observations are not proof of every callback, gesture, RF behavior, current or independent IMU feature. Verified published commit before changes. Relevant local archive sources and edited current docs were compared with the published Git blob hashes. Published `WatchSettings.h` differs from the original 8.6 overlay: `inactivity_ms = 000` (zero). The supplied policy explicitly uses 5000 ms, and the setter rejects zero. Preserve the user-owned header; document use of `get_settings()` rather than treating `Settings{}` as a valid settings reset. Do not silently restore a historical initializer.
- **Approved sequence:** Stage 8.7 remains final framework documentation/internal regression and cleanup. Stage 8.8 is a separate user-directed reference application: collect desired behavior, implement agreed behavior in `watch_ui/application/`, use existing public mechanisms, explain code, protect EEZ export, discuss material framework extensions first. No invented screens or actions in 8.7. Stage 9 follows 8.8, with CPU wake frequency measurement and power optimization.
- **Cleanup:** inspected published tree (314 tracked blobs, 3 pinned submodules) and all 35 CMake manifests/helpers across the first-party components; compared 79 tracked C/C++ translation units to explicit source lists. `watch_ui/watch_ui/WatchApplication.cpp` is the only tracked translation unit not named by a build manifest; it contains three comment lines, no definitions, and is intentionally not compiled. Remove that one obsolete file locally (ZIP cannot delete it). Retain `WatchApplication.h`, user settings compatibility API, screen skeletons, core empty event header, generated UI and EEZ editor state, lockfiles, SDK configuration, submodules, historical design records and diagnostic APIs. No broader unreferenced-symbol/linker or third-party audit claimed. Source changes are limited to corrected documentation path in the existing compile-time font error and an outdated TimerPool comment. No runtime logic, dependencies, storage, generated files, tasks, timers, driver configuration or version changes.
- **Regression actually run after removal:** GCC C++17 `-Wall -Wextra -Werror -pedantic`, UBSan (no recovery); actual WatchUI owner, EventBridge, ScreenManager, TimerManager, core EventBus and published default application + three screen sources compiled/linked against deterministic host interface mocks. Model suite 8,207 assertions, including 2,000 randomized BOOT holds, timer capacity/eligibility/restart/no catch-up, FIFO overflow/status coalescing/recipient removal/shutdown discard, touch sequence gaps and four gesture types. Same model suite repeated in both executables, not independent coverage. Default owner 274 assertions across 31 wait checkpoints (8 mock shows, 9 sleeps including fault cleanup, 1 mock native click); includes 5 s inactivity, awake wrist not extending, consumed waking touch, held pointer, USB invalid-sample retention/disconnect, BOOT/POWER, deferred settings and step independence, correlated shutdown and recovery, failed show/headless. Replacement application with no DisplayPolicy or supplied app linked: 150 assertions across 13 wait checkpoints, 3 mock shows/2 sleeps, dark boot, no implicit USB/input wake, logical selection while asleep, mock fade completion, global/screen routing and consumption, independent timer IDs/modes, shutdown interlock/recovery. 8,631 assertions counting the repeated model suite once (8,207 + 274 + 150), all passed. These are deterministic control-flow checks, not real multitasking, hardware, LVGL rendering or ESP-IDF build. No harness or verification mode in source overlay. Native target build after cleanup not run here; user can verify with ordinary local build. Existing Stage 8.6 physical acceptance remains recorded. CPU wake frequency, current, other IMU axes and deferred checks remain open, not passed.
- **Documentation:** refreshed current architecture, task flow, application guide, display/input/timer/EEZ references, README, roadmap, decisions, validation, and this living record; fixed stale reference to the removed flat LVGL port document. See [Stage 8 regression and cleanup](watch_ui/Regression.md) for audit, exact test boundaries and migration command. No unnecessary deletion of historical evidence.
- **Delivery:** `meshcoreWatchUltraV2_8.7_source_files.zip` contains complete changed/new files only; extract into the verified `4344224` checkout, preserving local changes. Locally remove the obsolete `watch_ui/watch_ui/WatchApplication.cpp` (see regression page), then `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`. Do not erase NVS or SD. No GitHub writes, release or version increments. Next: verify user-published cleanup, then agree Stage 8.8 behavior and implement user-owned example application. Stage 9 remains measurement-first.

### Stage 9 — CPU wake frequency and power optimization (user-requested; planned)

After Stage 8.8, measure CPU wake count/rate and wake sources, light-sleep duration and CPU active time; compare BHI260AP wake/non-wake IRQ contribution (especially step reporting), batching/rates, task notifications and timers. Use optional, low-overhead diagnostics so measurement itself does not dominate idle behavior. Establish repeatable idle/battery current baselines and compare changes with wrist/touch/LoRa/BLE functioning and same test conditions. Preserve both FIFO IRQs and identity orientation until evidence and approval justify a different configuration. Do not mask non-wake IRQs merely to reduce wake count: the previous mask broke wrist wake. No Stage 9 code, measurements, new tasks or power claims in 8.7; review material choices with the user before implementation.

### Increment log template (append a new dated entry for each increment)

```text
Date:
Increment and scope:
Starting branch / full commit:
User-approved decisions resolved:
Files added / modified / removed:
Implemented behavior and public API changes:
Compatibility and migration notes:
Resource / power / performance impact (measured or estimated, identified):
Regression checks actually run (environment, counts, results):
Target build / startup / functional evidence (if provided):
Deferred or failed checks, known issues and limitations:
Documentation updated:
Complete-source delivery ZIP and installation instructions:
User acceptance status:
User-published commit (only after verified):
Next increment and unresolved decisions:
```

Update both progress tables and the current next-step line; retain prior entries. Avoid marking an increment complete merely because files were produced. Host test evidence, native ESP-IDF build evidence and physical behavior evidence are separate. If the user accepts an increment with deferred physical checks, record that acceptance and the unverified cases, without demanding the deferred checks again as a development gate.

## 17. Final framework acceptance criteria

The redesign is complete when the user can implement ordinary watch behavior wholly within the application directory, including selecting screens on wake, defining per-screen lifecycle and timers, controlling sleep and wake sources, consuming input and handling buttons/gestures/services. No normal behavior requires editing the framework, generated sources or hardware drivers. All agreed event and timer contracts are documented, owner boundaries hold, no new permanent task or compulsory application tick remains, and existing firmware and shutdown safety are preserved. Record relevant regression evidence and unresolved physical risks; user acceptance and publication remain explicit.
