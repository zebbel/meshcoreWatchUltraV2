# WatchUI framework redesign — Stage 8 living specification

**Repository:** `zebbel/meshcoreWatchUltraV2`  
**Branch:** `main`  
**Approved starting baseline:** `5d0255e00a7b9d6c8757d06f72d6718f527d2539` (`fixed display sleep`)  
**Repository location for this document:** `docs/WATCH_UI_STAGE8.md`  
**Last updated:** 2026-12-03  
**Status:** 8.1 framework foundation implemented and host-tested; target acceptance / publication pending  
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
| Inactivity | Sleep after 10 s of eligible inactivity on battery |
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
| 8.1 | Framework foundation | Existing task/Startup ownership; explicit display control/status; separate user application; safe blank-wake/full-frame/show/sleep; shutdown transaction regression; preserve behavior during transition | Implemented; host checks passed; target acceptance pending |
| 8.2 | Event system | Global-first dispatch, subscriptions, sleeping global handler, bounded delivery, status coalescing, overflow/reconciliation, producer nonblocking, all callbacks on owner | Not started |
| 8.3 | Application timers | Exactly 32 shared slots, ownership, one-shot/repeat, eligibility modes, stop/restart/query, no catch-up, callback mutation, no new periodic wake or task | Not started |
| 8.4 | Screen management | Static registration, once-only init, enter/exit/wake/sleep ordering, selected versus visible, selection while asleep, both EEZ/C++ navigation, no duplicates or stale generated screen index | Not started |
| 8.5 | Input and gestures | Raw inputs, BOOT/POWER semantics, configurable source/gesture handling, wake-contact choices, exclusive gesture arbitration, LVGL cancellation, coalescence and overflow recovery | Not started |
| 8.6 | Initial application | Main/Charging/Pairing classes; migrate startup, brightness, wake, USB and 10 s timeout policies; framework policy-free; remove mandatory application tick; document application workflow | Not started |
| 8.7 | Documentation and integrated regression | Complete public API/type/event/timer/lifecycle reference, updated architecture/task diagrams and development guide; relevant integrated checks and actual acceptance evidence | Not started |

**Current next step:** User builds and accepts/publishes the 8.1 source overlay. Then read the actual latest published commit and discuss/resolve the 8.2 event queue/capture/subscription decisions before implementation. Do not mark the next increment accepted or published without evidence.

## 14. Decisions still open

The approved architecture is not permission to invent important details. The following items were explicitly left open or arise from the agreed requirements and must be resolved before the relevant implementation. They are engineering questions, not additional approved decisions. Routine non-material implementation details may be chosen consistently with the requirements and documented.

| Open item | Resolve before | Required outcome |
|---|---|---|
| Public API signatures, owner validation, command acceptance/completion semantics, transition requests during callbacks | 8.1 / relevant API | 8.1 resolved for display API; see `Display.h` and increment log. Later event/timer/navigation interfaces still open. |
| Staged migration and application CMake dependency layout, old hook compatibility, any file moves/deletions | 8.1 | 8.1 uses same component, application-owned `sources.cmake`, retained compatibility path and headers; no deletions. Native build pending. |
| Event queue capacities, per-pass budgets and payload sizes | 8.2 | Bounded memory and latency, no producer blocking; present RAM/power implications |
| Event capture sources, subscription union, observed-transition ordering and recovery semantics | 8.2 / 8.5 | Honest event availability, protected internal input/safety processing, no unnecessary task wake |
| Timer ID/owner representation, duplicate/start/restart semantics, capacity errors, eligibility defaults | 8.3 | Precise 32-slot contract, safe callback mutation |
| EEZ direct-navigation observation, transition completion and asleep selection, nested callbacks | 8.4 | Preserve EEZ internal state and generated source; no duplicate lifecycle or unsafe callbacks |
| Exclusive touch gesture arbitration and wake-contact forwarding | 8.5 | No action already fired by LVGL can be retroactively canceled; define capture timing, cancellation and latency tradeoffs |
| BOOT classification thresholds and gesture timing defaults | 8.5 | Configurable, tested and accurately documented derived semantics |
| Initial settings persistence schema, if actual persistent settings are required rather than documented example | 8.6 | No unapproved NVS schema change; separate namespace and version/error handling |
| Generated `ui_tick()` service schedule after removal of mandatory application tick | 8.3 / 8.4 | Correct generated updates without unnecessary polling or generated file edits |

An open item may be resolved through a later user-approved decision. Record the chosen option, rationale and date in section 15 or the increment log; do not erase the history of the decision.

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
| Implementation sequence | Seven increments (8.1–8.7) recommended and recorded; preserve working functionality and ask before additional material decisions |

## 16. Progress log — update after each successful increment

**Progress: 1 / 7 implementation increments delivered and host-tested; 0 / 7 target-accepted.**

| Step | Implementation | Host regression | Target acceptance | Published commit |
|---|---|---|---|---|
| 8.1 | Delivered | 23 scenarios passed (183,436 assertions); CMake source registration passed | Pending native build / user acceptance | Not published |
| 8.2 | Not started | Not run | Not started | — |
| 8.3 | Not started | Not run | Not started | — |
| 8.4 | Not started | Not run | Not started | — |
| 8.5 | Not started | Not run | Not started | — |
| 8.6 | Not started | Not run | Not started | — |
| 8.7 | Not started | Not run | Not started | — |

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
