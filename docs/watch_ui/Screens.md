# Screen management and navigation

[Manual home](../README.md) · [Section index](README.md)

[Application guide](ApplicationDevelopment.md) · [WatchUI](WatchUI.md) · [Events](Events.md) · [Timers](Timers.md) · [EEZ](EEZ.md) · [Screen.h](../../watch_ui/watch_ui/include/Screen.h) · [Navigation.h](../../watch_ui/watch_ui/include/Navigation.h)

## Add a screen

1. Design and export the screen in EEZ Studio. Keep all generated sources unchanged.
2. Add a C++ class deriving from `watch_ui::Screen` under `watch_ui/application/screens/`. Instantiate it with static lifetime alongside the other screen instances in `application/Application.cpp`, and list its `.cpp` in `application/sources.cmake`.
3. Register the instance from `application::init()` after generated objects have been created. Use the exact enum and object pointer from generated `screens.h`.
4. Override only the callbacks you need. Use component getters, screen-owned timers and subscriptions rather than adding another task.

The supplied Info, Main, Activity, Settings and its subpages, GPS, Sleep, SleepGuards, Charging, Pairing and Shutdown classes implement the application. Keep generated widgets and bindings unchanged; add behavior in the user-owned classes. The following snippet illustrates replacing the current MainScreen class (not an additional class of the same name):

```cpp
#include "Screen.h"
#include "AXP2101.h"
#include "screens.h"

namespace watch_ui::application {
class MainScreen : public Screen {
public:
    void init() override {
        // Check these return codes in real application code.
        subscribe(EventType::BatteryStatusChanged);
        start_timer(1, 1000, true, TimerMode::ScreenVisible);
    }
    void on_wake() override { update_battery(); }
    void on_enter() override { update_battery(); }
    void on_timer(TimerId id) override {
        if (id == 1) update_battery();
    }
    bool on_event(const UIEvent &e) override {
        if (e.type() == EventType::BatteryStatusChanged) {
            update_battery();
            return true;
        }
        return false;
    }
private:
    void update_battery() {
        const auto battery = hardware::axp2101::get_battery_state();
        if (battery.percentage_valid)
            lv_bar_set_value(objects.battery_bar, battery.percentage, LV_ANIM_OFF);
    }
};
}
```

In the existing `Application.cpp`, the static `main_screen` instance is registered with `navigation::register_screen(SCREEN_ID_MAIN, objects.main, main_screen)`. Info, Charging, Pairing and Shutdown use the same registration pattern. Every controller is private to `Application.cpp`; `ShutdownScreen` is an ordinary screen and uses `navigation::previous()` for Cancel. Keep `controller::init()` and the global event/timer hooks unless intentionally changing the application behavior; the normal startup policy is dark unless charging or pairing requires wake.

## Navigation API

Namespace `watch_ui::navigation`, header `Navigation.h`. Calls and queries are owner-only, not ISR-safe. `ScreenId = int32_t`, `none = 0`. Generated IDs come from `screens.h`.

| Signature | Contract |
|---|---|
| `esp_err_t register_screen(ScreenId id, lv_obj_t *object, Screen &screen)` | During `application::init()` only, after generated objects exist. Reject wrong ID/object, duplicate instance or ID, and wrong task/closed registration. Static instance must remain alive; no unregister. |
| `esp_err_t show(ScreenId id)` | Accept a deferred latest-wins selection request. Does not wake the display. `ESP_OK` means accepted, not loaded. Invalid ID -> `ESP_ERR_INVALID_ARG`; unavailable/wrong owner/fault/shutdown -> `ESP_ERR_INVALID_STATE`. Same selected ID is a no-op when applied. |
| `esp_err_t back()` | Invoke the active registered screen’s `on_back()` once on the WatchUI owner when fully visible and awake. Wrong owner, pending navigation, transitions, sleep, fault or shutdown -> `ESP_ERR_INVALID_STATE`; no registered handler or unsupported Back -> `ESP_ERR_NOT_SUPPORTED`. Returns the handler result. Does not implicitly wake or navigate. |
| `ScreenId selected()` | Logical selection, including while asleep; `none` before initialization or off owner. |
| `ScreenId previous()` | Last committed logical selection; `none` before first change or off owner. Same-page and discarded requests do not change it. |
| `ScreenId requested()` | Latest queued selection if any, otherwise selected; `none` before initialization or off owner. A shutdown hold can discard an uncommitted request. |
| `ScreenId visible()` | Selected ID only when its generated transition completed and the panel is successfully awake; otherwise `none`. Visibility is software state, not optical measurement. |
| `bool is_transitioning()` | Selected generated target is not yet ready (including a load deferred until wake); false off owner. Use display status to distinguish sleep/fault. |

A registered class is optional for a valid generated ID; if omitted the screen is still loadable through native EEZ actions, but has no user lifecycle/timer/event callbacks. Registry capacity follows the generated ID range, not a second fixed screen limit. The export contract is contiguous screen IDs starting at 1 and corresponding pointers in the first fields of `objects`, as used by generated `ui.c`. The framework discovers the initial generated loading/active screen through LVGL 9.5 getters after `ui_init()`; it does not force Main as an application policy. Check this contract after regenerating EEZ source.

```cpp
navigation::show(SCREEN_ID_CHARGING); // may select while asleep
// Wake only if application policy wants to show it now:
display::wake();
```

Both these requests are deferred, executed outside application/LVGL callbacks. Navigation is applied before ordinary display requests in an owner pass. Callbacks that request another selection queue the next request; no nested lifecycle invocation. Logical selection changes once per applied target. An in-progress generated fade is allowed to finish before invoking another generated load; the latest logical selection is the eventual load target. During intermediate fades no screen handler or visible timer is enabled. Repeated same-ID requests do not create a new animation. A shutdown hold cancels unexecuted navigation requests and prevents new requests. Recovery restores the prior applied display power and retained logical selection, not an arbitrary screen.

## Global Back

The shared EEZ button lives on StatusOverlay. Its single LVGL click handler calls `navigation::back()`. Implement the destination or custom action in the individual controller, for example:

```cpp
esp_err_t SettingsScreen::on_back() {
    return navigation::show(SCREEN_ID_MAIN);
}
```

A settings subpage can return to `SCREEN_ID_SETTINGS`, or validate pending changes before requesting navigation. The base handler returns `ESP_ERR_NOT_SUPPORTED`; Back is intentionally unavailable on Info and Pairing. Shutdown delegates to the existing guarded Cancel behavior. No generic history stack is maintained; `previous()` is only the last committed selection. Keep the normal navigation gateway, not direct LVGL screen loads.

## Lifecycle

All callbacks run in the existing WatchUI task and must be bounded and nonblocking. Registration closes after `application::init()`; then each registered `init()` runs once in generated ID order, followed by the initial selected screen's `on_enter()`. Use generated object references only on this task.

| Callback | Contract |
|---|---|
| `init()` | After EEZ creates the objects, once for each registered class. |
| `on_exit()` | Old logical selection before ID changes. Its visible routing is already disabled. |
| `on_enter()` | New logical selection, including asleep; not a claim that fade has completed. |
| `on_wake()` | Selected screen on actual display wake, before blank transition service and full-frame show. Not called solely for awake navigation. |
| `on_sleep()` | Selected screen before ordinary sleep or forced shutdown suspension; no duplicate for a panel already asleep. Not called just for navigation. |
| `on_back()` | Explicit Back action for the fully visible awake controller. Return the result of a deferred navigation request or custom bounded action; default is `ESP_ERR_NOT_SUPPORTED`. |
| `on_activity(const input::Activity&)` | Existing owner-pass snapshot after the optional global activity observer and before deferred requests/timers. Only the logically selected registered screen; also available asleep/transitioning, but not while a different selection is pending, shutdown-held, or faulted. No independent wake/deadline. |
| `on_event(const UIEvent&)` | Unconsumed eligible subscribed event, only for the selected, loaded, awake screen. Return consumption; raw press captures the contact, live gesture/move/release may cancel the remaining native interaction. See [Input](Input.md). |
| `on_timer(TimerId)` | Eligible expiration of this instance's timer. Inactive screens can receive Always/DisplayAwake timers as requested. |

```mermaid
sequenceDiagram
    participant A as Application
    participant M as ScreenManager
    participant S as Old screen
    participant N as New screen
    participant E as Generated EEZ / LVGL
    A->>M: show(new) (deferred)
    M->>S: disable visible routing, on_exit()
    M->>N: selected ID changes, on_enter()
    M->>E: original generated loadScreen(new)
    E-->>M: SCREEN_LOADED
    Note over M,E: reconcile after LVGL service, enable routing if panel awake
    M->>N: subscribed events / eligible timers
```

Selecting while asleep calls exit/enter without waking the panel or running LVGL. Its generated physical load and `ui_tick()` are deferred until wake, so EEZ's private current-screen index may still describe the previously loaded/queued screen during sleep. On wake, settle any prior in-flight fade while blank, load the selected target, invoke lifecycle wake before rendering, refresh generated bindings and complete a full frame before showing. LVGL completion is observed using `LV_EVENT_SCREEN_LOADED`; startup discovery uses `lv_display_get_screen_loading`. No fixed 250 ms assumed success. A bounded 2 s completion guard per generated transition faults headless on timeout; failed render/load does not create visibility. Fault cleanup disables visible routing and cancels pending selection without fabricating a normal sleep callback. A pending shutdown during blank wake prevents show when observed. Normal awake transition retains the generated 200 ms fade. LVGL pointer interaction is cancelled/disabled during transition; on completion it resumes only after a held contact is safely released. This is transition safety; [Input](Input.md) defines per-contact capture, cancellation and waking-contact forwarding. Clear screen-local input state in `on_exit`/`on_sleep`, because departed screens need not receive a cancellation callback.

## Selected-screen activity

Override `on_activity(const input::Activity &activity)` when a screen needs loss-resistant reconciliation or accepted pointer/BOOT observations even when its visible event routing is unavailable. The default method is empty. The snapshot is the same one supplied to the optional global activity observer; it does not consume, synthesize or capture raw pointer events. Do not treat it as a physical edge counter or periodic tick. Keep the callback bounded and owner-only. Use `navigation::visible()` and `display::get_status()` before allowing visible-page input. Do not issue safety-sensitive actions merely because an activity callback ran.

`ShutdownScreen` uses this hook to reconcile the current power transaction after a failed shutdown, cancel with BOOT, and pause/restart its screen-owned confirmation timer around held touch. MainScreen uses the hook for loss-resistant carousel input reconciliation. ActivityScreen refreshes step history while visible, without a separate timer. See [Input](Input.md).

## Screen-owned timers and events

`Screen::start_timer(id, interval_ms, repeat=false, mode=TimerMode::ScreenVisible)`, `stop_timer(id)`, `restart_timer(id)`, `is_timer_running(id) const`. Same shared 32-slot pool as global `timer::*`, but IDs scoped to the instance. Screen defaults to ScreenVisible; global defaults to DisplayAwake. The instance must be registered; methods are owner-only. Invalid-state/argument, missing-ID and full-pool errors follow [Timers](Timers.md). A suspended registered timer still counts against capacity, resumes with a full interval and never catches up missed callbacks. Always can run while inactive/asleep (including headless after successful initialization); DisplayAwake can run for inactive screens while panel awake. ScreenVisible only after completed transition and successful show. All suspend for PowerService hold.

`Screen::subscribe(EventType)`, `unsubscribe(EventType)`, `is_subscribed(EventType) const` are per-instance and owner-only. Initially empty, remain configured across selection/sleep; the producer union includes only the actually visible screen. The global handler runs first if subscribed; true consumes the event. Otherwise the captured visible screen recipient may run if still eligible/subscribed. A pending request to change selection prevents further screen routing before that selection is applied. Stale screen recipient bits are removed from the bounded UI queue when visibility changes or a subscription is removed; global deliveries remain intact. Global unsubscribe does not discard independent screen delivery. Events queued in the upstream core EventBus can still reach the bridge later; the no-stale-routing guarantee starts at UI bridge enqueue, not at a physical hardware edge. Reconcile from authoritative snapshots in enter/wake/overflow callbacks. Combined callback count is at most 16 per owner pass; a record can invoke up to two handlers. No screen callback from Main, NimBLE or ISR.

## EEZ export integration

The existing component builds only `generated/ui.c` with `loadScreen=watch_ui_generated_loadScreen`. The framework exposes the original C-linkage `loadScreen(enum ScreensEnum)` symbol as a deferred gateway for EEZ actions in other translation units. The generated private `currentScreen` and fade are still updated by the renamed original function at physical-load time. Generated `ui_init()` uses its same-translation-unit original loader; the framework synchronizes its actual initial target after init. Check future generated `ui.c` for new direct same-TU calls, and update the component source list when export adds files. Direct raw `lv_screen_load*()` or direct use of the renamed implementation bypasses generated bookkeeping and is unsupported (detectable unexpected active/loading state faults rather than reports stale visibility). No generated source edits. Work-triggered binding refresh remains; no mandatory periodic application tick.
