# WatchUI application and screen timers — Stages 8.3–8.4

[Public header](../../watch_ui/watch_ui/include/Timer.h) · [WatchUI](WatchUI.md) · [Application guide](ApplicationDevelopment.md) · [Living specification](../WATCH_UI_STAGE8.md)

The existing WatchUI task owns a fixed shared pool of 32 records. There is no timer task, SDK timer per record, dynamic allocation or compulsory application/EEZ tick. Time is monotonic (`esp_timer_get_time`, microseconds internally); the public interval is milliseconds (`uint32_t`, strictly positive). Actual delivery is subject to RTOS tick rounding, task scheduling, current rendering and other bounded callbacks; no real-time delivery guarantee.

## Global application API

Namespace `watch_ui`; include `Timer.h` (also included by `Application.h` and `watch_ui.h`). `TimerId = uint16_t`, scoped to its owner. The supplied default display policy uses global ID **0** for its inactivity timer; select other IDs for your own global timers or change that policy's ID consistently. Registered screen instances now have independent local IDs through `Screen::start_timer`, `stop_timer`, `restart_timer`, `is_timer_running` (see [Screens](Screens.md)). The same fixed pool is shared; screen default mode is ScreenVisible.

| Operation | Contract |
| --- | --- |
| `esp_err_t timer::start(TimerId id, uint32_t interval_ms, bool repeat=false, TimerMode mode=TimerMode::DisplayAwake)` | Register or replace the owner's ID; restart full interval if eligible. Replacement succeeds even with all 32 slots occupied. |
| `esp_err_t timer::stop(TimerId id)` | Remove and release a registered slot. |
| `esp_err_t timer::restart(TimerId id)` | Reset the stored interval for a still-registered timer; a suspended registration stays suspended. |
| `bool timer::is_running(TimerId id)` | True if registered, including suspended. False on wrong task or before initialization. |
| `void application::on_timer(TimerId id)` | Global owner callback, called only on WatchUI. The delivered `Application.cpp` forwards ID 0 to `policy::on_timer` first. |

Only call these APIs from the WatchUI task after application initialization begins. Not ISR-safe or cross-task. `ESP_OK` means the timer registry change is complete (not that a callback has run). `ESP_ERR_INVALID_STATE` for wrong task/before initialization; `ESP_ERR_INVALID_ARG` for zero interval, invalid mode or `ScreenVisible` with global owner; `ESP_ERR_NO_MEM` for a new ID when all slots are occupied; `ESP_ERR_NOT_FOUND` for stop/restart of an unknown ID. A one-shot is removed before its callback, so restarting an expired one-shot requires `start()` rather than `restart()`. No timer ID is persisted.

## Eligibility and scheduling

| Mode | Behavior |
| --- | --- |
| `Always` | Eligible while the display sleeps or is awake; can run headless if application initialization completed. It does not itself wake the panel. |
| `DisplayAwake` (default) | Eligible only after successful full-frame show (applied `display::State::awake`). Suspended during sleep, waking, sleep transition and faults. |
| `ScreenVisible` | Eligible only while its screen owner is visible and the display is awake. Public owner-bound screen methods in 8.4; the screen must be selected, loaded and visible. Rejected for global owner. |

All modes suspend for a forced PowerService UI hold. Registered timers remain registered unless the application removes them. When eligible again, start a full normal interval, not the remaining interval or missed callbacks. No deadline is reported for suspended timers. Before each callback the owner checks the current shutdown request; an already executing callback cannot be preempted. Normal timer callbacks do not run during a held shutdown. On recovery, Always timers rearm when the hold is lifted and display-eligible timers rearm on successful show. The optional synchronous applied display-transition observer can cancel/rearm its own timer; this is not a timer callback.

At each dispatch boundary capture at most one due expiration per slot. Callback mutations invalidate captured work for the changed slot; a newly started/restarted timer is eligible for delivery on a later pass. One-shots free the slot before callback; repeating deadlines advance from actual delivery time, without catch-up. Ordering of simultaneously due slots is internal slot order, not a public priority guarantee. Up to 32 expirations can run per owner pass, then return to rendering and scheduling; keep callbacks bounded and nonblocking. Events keep their independent 16-callback budget. Input reconciliation precedes timer dispatch, so an already-observed activity or charger transition can cancel/rearm the default timeout before expiration. Display requests from callbacks remain deferred, with eligibility based on applied state, not the requested target. The owner waits for the earliest eligible timer, LVGL deadline or held-pointer deadline, or a notification. No 100 ms timer is created by the framework. LVGL itself may still schedule refresh/animation work.

## Example: clock refresh

Adapt the existing hooks; do not define duplicates or remove the display-policy forwarding unintentionally.

```cpp
#include "Application.h"
#include "Timer.h"

namespace watch_ui::application {
    constexpr TimerId clock_refresh = 1;

    void init() {
        policy::init();
        timer::start(clock_refresh, 1000, true, TimerMode::DisplayAwake);
        display::wake();
    }

    void on_timer(TimerId id) {
        if (policy::on_timer(id)) return;
        if (id == clock_refresh) {
            // Read the cached time service and update your own EEZ objects.
        }
    }
}
```

Handle errors from timer creation in production code. For immediate screen content update use `Screen::on_wake()` and `on_enter()`; the optional `display::set_transition_handler()` observer supports the default display policy. A repeating awake timer restarts its interval after show; it does not run before the first visible frame. Use `Always` only for work that really needs to execute with the panel off.

## EEZ refresh

Generated `ui_tick()` is called on blank wake and before rendering following delivered events, timer callbacks, observed mandatory input changes/accepted pointer activity and held-pointer reads. Ordinary LVGL deadlines do not by themselves request another generated tick. `watch_ui::eez::request_refresh()` (in `watch_ui.h`) explicitly queues a coalesced owner-only refresh; a request made asleep is retained until wake, without waking the panel or imposing a deadline. Calls during generated refresh are coalesced into that refresh to avoid self-triggered loops. Requests rejected in uninitialized/fault/shutdown states or from another task (`ESP_ERR_INVALID_STATE`). For generated code requiring periodic evaluation, start an eligible application timer; generated refresh follows the callback even if its body does nothing. Native LVGL animation/render scheduling remains independent. Current three generated screen ticks are empty; no export changed. Native and programmatic navigation lifecycle integration is in 8.4; selection and completed transitions also request generated refresh.

## Default inactivity policy

`application/DisplayPolicy.cpp` preserves the user-published 5,000 ms inactivity default, 40% brightness, button/touch/wrist wake, USB stay-awake and wake-touch suppression. It creates a one-shot only when awake on battery without an accepted held pointer. Relevant activity resets the interval; USB or held contact cancels it; unplug starts a fresh interval. Settings changes recalculate remaining time relative to last activity; invalid charger samples retain last valid indication. Wrist alone does not reset awake timeout. If the pool is full and the default timer cannot be registered, the application logs the error and remains awake until a later policy rearm succeeds; the framework does not impose a fallback timeout. The old policy deadline hook and `application::tick()` are removed from active code. Stage 8.6 uses the optional `input::set_activity_handler` for loss-resistant reconciliation on existing owner passes, not a periodic deadline of its own. No persistence or hardware change.

Stage 8.7 reran the actual timer pool and owner integration with mocked peripherals; no capacity, callback or scheduling changes. See [regression and cleanup](Regression.md). Stage 8.8 examples should use the existing global and screen-owned timers rather than adding periodic work to the framework.
