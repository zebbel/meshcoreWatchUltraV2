# WatchUI — owner, explicit display controller and application boundary

[Documentation home](../README.md) · [Display API](../../watch_ui/watch_ui/include/Display.h) · [Framework header](../../watch_ui/watch_ui/include/watch_ui.h) · [Owner source](../../watch_ui/watch_ui/watch_ui.cpp) · [Application guide](ApplicationDevelopment.md) · [Stage 8 living specification](../WATCH_UI_STAGE8.md)

**Stage 8.6 implementation:** one unpinned task, priority 4, 16 KiB internal stack. Exclusive LVGL, EEZ and panel owner after Startup. Main retains other hardware operations and forwards changed cached values; no extra hardware polling. A Main-owned observer copies subscribed core events into the separate bounded UI queue. The 16-report touch FIFO, overflow cancellation/reconciliation and wake-contact choice and pre-LVGL arbitration are implemented. The existing EEZ object tree is retained during sleep.

Normal display policy belongs to [the application](../../watch_ui/application/), not to the framework. Stage 8.1 moves the previous behavior into `Application.cpp` and `DisplayPolicy.cpp`; Stage 8.2 adds [global event subscriptions](Events.md); Stage 8.3 adds the [32-slot timer pool](Timers.md) and removes the mandatory application/EEZ tick and policy deadline hook. The loss-resistant input/accepted-pointer bridge is a generic mechanism; Stage 8.6 replaces the required policy hooks with optional public activity and applied-transition observers. Stage 8.4 adds [static screen classes, lifecycle and the unified navigation gateway](Screens.md), with independent screen subscriptions/timers and no additional task. Stage 8.5 adds [input/gesture arbitration and independent source controls](Input.md).

```mermaid
flowchart TD
A[Startup] --> B[Init LVGL and pointer / ui_init]
B --> C[Application init and policy]
C --> Q{Requested display target}
Q -->|Wake| W[Blank wake / resume / generated refresh / full redraw / show]
Q -->|Stay asleep| S[Keep panel asleep]
W --> G[Raw/gesture arbitration then optional events: combined 16 callbacks]
S --> G
G --> E[Process input snapshots and application policy]
E --> P{Application power request}
P -->|Sleep| D[Suspend / sleep]
P -->|Wake| W
P -->|None| X[Dispatch due eligible timers]
X --> T[Apply requests / refresh on work / LVGL if awake]
D --> J[Wait for notification or earliest eligible deadline]
T --> J
J --> G
E -->|System shutdown transaction| H[Force quiescence / acknowledge]
H -->|Recovery| R[Restore prior applied state]
R --> E
```

## Display controller API

Namespace `watch_ui::display`, declared in `Display.h` (also included by `watch_ui.h`). The controller handles blank wake, safe complete-frame rendering, panel show, LVGL suspend and panel sleep. It does not choose startup visibility, inactivity, USB behavior, wake sources or screens.

| Signature | Contract |
|---|---|
| `esp_err_t wake()` | Owner only, after UI initialization. Request visible display. |
| `esp_err_t sleep()` | Owner only, after UI initialization. Request display sleep. |
| `esp_err_t set_brightness(uint8_t percent)` | Owner only; 0–100 percent, retained even while asleep. |
| `Status get_status()` | Task-safe cached copy, no hardware I/O; usable before startup. |
| `bool is_awake()` | Task-safe, true only in applied `State::awake` after successful show. |
| `esp_err_t set_transition_handler(TransitionHandler)` | Optional synchronous applied-transition observer, owner-only, no replay; null unregisters. See application hooks below. |

Calls are not ISR-safe. Power/brightness commands return `ESP_OK` for acceptance, not completion. They update requested status and are applied outside the submitting application/EEZ/LVGL callback, at a safe owner boundary. Multiple requests before that boundary are latest-wins; an already executing transition completes safely before its next requested target is applied. Idempotent requests do not cause repeated physical transitions. Wrong task, uninitialized controller, fault or pending/active system shutdown return `ESP_ERR_INVALID_STATE`; brightness above 100 returns `ESP_ERR_INVALID_ARG` when admission is otherwise allowed. No direct panel or LVGL calls from these public request functions.

### State and status

| `State` | Meaning |
|---|---|
| `uninitialized` | Before owner initialization; no display commands accepted. |
| `sleeping` | Successful applied sleep or initially sleeping panel. |
| `waking` | Blank wake/render sequence in progress; not yet visible. |
| `awake` | Complete-frame show succeeded. |
| `sleeping_pending` | Owner is executing suspend/sleep. |
| `fault` | Initialization/transition/render error latched; physical state may be uncertain. Headless network continues. |

| `Status` field | Meaning |
|---|---|
| `state` | Applied transition state; not a physical optical measurement. |
| `requested_awake` | Latest ordinary requested target; forced system suspension overrides it. |
| `shutdown_held` | System shutdown suspension owns the display. |
| `requested_brightness_percent` | Latest accepted brightness request, 0–100. |
| `applied_brightness_percent` | Driver's successfully retained brightness setting, even while asleep/blank; not optical output. Both values are initialized from the panel on owner startup. |
| `last_error` | Latched display/initialization error, `ESP_OK` when none; not the last rejected API argument. Task allocation failure is reported as `ESP_ERR_NO_MEM`. |
| `revision` | Changes on published request/status changes, boot-local uint32_t. Compare equality rather than relying on an unbounded counter. |

State diagram (ordinary requests are executed only after callback return):

```mermaid
stateDiagram-v2
    [*] --> uninitialized
    uninitialized --> sleeping: owner and sleeping panel ready
    sleeping --> waking: accepted wake applied
    waking --> awake: full redraw and show succeed
    awake --> sleeping_pending: sleep applied or shutdown
    sleeping_pending --> sleeping: suspend and panel sleep succeed
    uninitialized --> fault: init failure
    waking --> fault: wake/render/show failure
    awake --> fault: service/brightness failure
    sleeping_pending --> fault: sleep failure
```

Fault handling remains headless, no automatic panel retry. If application initialization was never reached, no off-screen touch scanning policy has been supplied and the fault cleanup requests touch sleep; other components continue. An explicit retry of Main-only task creation is possible only before an owner exists, as in the original implementation.

## Other public interfaces

Namespace `watch_ui`:

| Signature | Contract |
|---|---|
| `void init()` | Main only; create owner, which waits for Startup. |
| `void loop()` | Main only; compare snapshots and notify UI; never render. |
| `bool is_owner_task()` | Task context; true only on the existing WatchUI task. |
| `esp_err_t input::set_touch_wake_enabled(bool enabled)` | Owner-only offscreen preference: choose `wake_only` or `sleeping` when the master touch source is enabled. `input::set_source_enabled` independently controls awake/offscreen touch and other sources. See [Input](Input.md). |
| `Settings get_settings()` | Owner-only application preferences in RAM. |
| `esp_err_t set_settings(const Settings &settings)` | Validate and apply accepted application settings in RAM; no SD write. |
| `esp_err_t load_settings()` | Owner-only explicit SD reload; startup calls it once. |
| `esp_err_t save_settings()` | Owner-only explicit SD save; synchronous filesystem operation. |
| `esp_err_t reset_settings()` | Apply default preferences in RAM; no SD write. |
| `bool settings_dirty()` | RAM differs from the last confirmed primary configuration, or no primary has been confirmed. |

The original `Settings` member names and order remain source-compatible; new preferences are appended. `Settings{}` contains the normal watch defaults. Application-owned `WatchSettings.h` and `WatchSettingsFields.inc` define the schema, and `WatchSettings.cpp` owns persistence. Direct framework requests remain independent of the saved preferences. Read [ApplicationSettings](ApplicationSettings.md) for the schema, errors, extension and SD access rules. No NVS changes.

## Initial application policy and scheduling

The **historical Stage 8.6 application** explicitly requested startup wake, 40% brightness, and slept after 5 s of eligible inactivity on battery. Stage 8.8 replaces that policy; see [ApplicationFlow](ApplicationFlow.md). POWER short, BOOT press and the POWER confirmation hint wake or reset activity; wrist wakes asleep only. Touch wake is consumed by default until active release; `ForwardIfHeld` is available. Valid normal `BatteryState::charger_connected` (VBUS good AND NOT VINDPM) holds the display awake even when fully charged; disconnection starts a new timeout. Invalid PMU sample retains last valid indication. The separate conservative `external_power_possible` is only for System/shutdown safety. A held accepted native pointer (or captured awake application contact) protects against inactivity. No message wake. All these decisions can be changed in the user application.

Stage 8.3 removes the fixed 100 ms application/EEZ cadence. The application owns a one-shot inactivity timer (global ID 0). The SD settings store reserves global ID 1 for exceptional release retries only. The owner waits for the earliest eligible timer/LVGL/transition guard/33 ms held-pointer deadline or a notification. Only eligible Always timers and subscribed global events run asleep; no LVGL service or generated refresh while asleep. EEZ refresh is work-triggered, with optional `eez::request_refresh()`; see [Timers](Timers.md). Stage 8.2 adds a fixed 64-record FIFO and nine latest-value slots, no new task, heap allocation or periodic polling. Stage 8.4 observes LVGL completion for each generated fade, settles prior transitions while blank and shows only a complete selected frame. A bounded 2 s guard per transition faults if completion is not observed. Screen routing and ScreenVisible timers start only after completion and awake state; no raw LVGL pointer forwarding during an incomplete transition.

### Application hooks

[WatchApplication.h](../../watch_ui/watch_ui/include/WatchApplication.h) declares the only required application hooks: `application::init()` once after EEZ objects and the initially sleeping panel are ready; `application::on_event(const UIEvent&)` for subscribed notifications (return true to consume; raw/live gesture arbitration may capture the remaining native contact); `application::on_timer(TimerId)` for global timers. The framework does not include the user application's private `Application.h`. No `application::tick()` or private default policy hook. The supplied `ApplicationController.cpp` registers two optional observers during application init. After the global activity observer, the existing owner pass calls the selected registered screen's optional `on_activity()` unless a different selection is pending or the UI is held/faulted. This does not add a periodic callback deadline or task; visible-screen events and timers retain their existing eligibility rules. Commands from callbacks remain deferred; callbacks must be bounded and nonblocking.

`input::Activity` fields: `boot_button_pressed` (observed known BOOT press), `power_button_pressed` (observed PMU short POWER press), `shutdown_confirmation_requested` (observed long POWER confirmation hint, independent of the ordinary source gates), `wrist`, `touch_press` (observed sequence change), `charger_valid`, `charger_connected`, `touch_activity` (accepted native or captured awake contact change), `pointer_held` (accepted native or captured awake contact, not a suppressed wake contact). Snapshot changes can coalesce. WatchUI tracks these sequences, seeds them at startup and discards retained button/confirmation hints on recovery; applications do not need to track the counters. `input::set_activity_handler` installs one optional owner callback; `nullptr` removes it. Initial sample seeds charger state after registration; then delivery occurs on existing normal owner passes, after input/optional events and before timers. It is not a periodic tick and creates no deadline. It does not replay earlier input, run headless on fault or run during shutdown. `input::request_activity_update()` requests one owner pass (e.g. deferred settings); it does not fabricate events or perform hardware I/O. Use [typed events](Events.md) for individual notifications.

`display::set_transition_handler(TransitionHandler)` installs one optional callback (`void(const display::Status&)`) for applied state changes outside locks. No immediate replay; `nullptr` unregisters. Unlike optional queued events this observes forced shutdown and fault transitions, with normal commands interlocked, so application can cancel timers on suspension. Both registration APIs and activity request require the owner and application initialization to have begun (`ESP_ERR_INVALID_STATE` otherwise); registration itself does not start a timer or wake the display. They are separate from the bounded optional event dispatch budget. A replacement app can omit either observer; the framework still reconciles pointers and enforces shutdown safety.

## System shutdown exception

PowerService remains the authority for a confirmed system shutdown. The framework cancels unexecuted ordinary power and navigation requests, forces LVGL/panel/touch suspension, acknowledges the exact transaction and rejects ordinary display commands while pending/held. All normal timer callbacks and optional input/event delivery are suspended; eligible registered timers restart their intervals on recovery. Recovery restores the prior applied awake/asleep state when possible and reports the result; ordinary USB/wake policy belongs to the application after recovery. No safety interlock, PMU, MeshCore or service changes. [PowerService](../services/PowerService.md), [LVGL port](LvglPort.md), [living specification](../WATCH_UI_STAGE8.md).

Stage 8.7 does not change runtime policy or owner mechanics. See [Regression and cleanup](Regression.md) for the audited baseline and accepted vs unverified behavior.
