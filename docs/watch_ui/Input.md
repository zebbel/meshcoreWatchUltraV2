# WatchUI input, gesture recognition and native pointer arbitration (Stage 8.5)

[Application guide](ApplicationDevelopment.md) · [Event types](Events.md) · [Screens](Screens.md) · [Input.h](../../watch_ui/watch_ui/include/Input.h) · [Living specification](../WATCH_UI_STAGE8.md)

## Configure from your application

Add to the existing `application::init()` after registration/policy initialization, or call from a screen/application callback. All configuration calls below are WatchUI-owner-only; they do not choose whether the display should wake.

```cpp
#include "Input.h"
#include "UIEvents.h"

// Inside your application init, not another entry point:
input::GestureSettings gestures{};
gestures.tap = true;
gestures.double_tap = true;
gestures.long_press = true;
gestures.swipe = true;
input::configure_gestures(gestures); // check return value
input::set_boot_long_press_ms(600);
input::set_wake_touch_policy(input::WakeTouchPolicy::Consume);
events::subscribe(EventType::TouchPressed);
events::subscribe(EventType::TouchReleased);
events::subscribe(EventType::TouchCancelled);
events::subscribe(EventType::Swipe);
```

The supplied application does **not** enable gesture recognition or subscriptions by default. BOOT classification is enabled at 600 ms by default; set zero to disable derived BOOT timing. Native widget clicks, the 5,000 ms inactivity timer, USB stay-awake, touch/button wake, and the existing wrist-wake policy are retained. Wrist wake was reported working after enabling both FIFO interrupt channels; the subsequent removal of the startup FIFO workaround awaits fresh-boot target acceptance. EEZ widget events continue through ordinary LVGL callbacks/actions; they are not duplicated as queued framework events.

## Three independent decisions: source, subscription, display policy

| API | Meaning |
| --- | --- |
| `set_source_enabled(Source::Touch, enabled)` | Master touch scanning gate in both display states; false requests controller sleep and cancels native contact. True restores active/offscreen mode according to display state and offscreen scan preference. |
| `set_touch_wake_enabled(enabled)` | Retained compatibility API: choose normal `wake_only` scanning vs `sleeping` while the display is off. Does not override the master source gate or change the display policy. |
| `set_source_enabled(Source::Wrist, enabled)` | Request only the BHI260AP wrist feature via its existing mailbox; gate ordinary wrist hints to UI. Does not alter step counter or other motion features. |
| `set_source_enabled(Source::Boot, enabled)` / `Source::Power` | Logical gate for ordinary UI button hints and default-policy key activity; **not** disabling physical GPIO/PMU interrupts, CPU wake or hardware safety. BOOT classification is inactive while its gate is disabled. PowerService's shutdown-confirmation hint and hardware 10 s cutoff remain independent. |
| `set_wake_touch_policy(WakeTouchPolicy policy)` | `Consume` (default) or `ForwardIfHeld`; sampled at successful display wake. |
| `configure_gestures(const GestureSettings&)` | Latest settings applied at the next owner pass; changing settings cancels pending recognition, not a native pointer action. |
| `get_gesture_settings()` | Owner-only requested settings; off-owner returns defaults. |
| `set_boot_long_press_ms(uint32_t ms)` | Change derived BOOT hold threshold; zero disables. Main applies latest value, discards classification if a threshold changes during a hold. |
| `set_wrist_diagnostics(bool enabled)` | Opt-in cached status logging on Main when wrist/config/error evidence changes; no polling or hardware I/O added. |
| `log_wrist_status()` | One explicit cached status diagnostic from owner. |

Control functions return `esp_err_t`: accepted `ESP_OK`, invalid enum/settings `ESP_ERR_INVALID_ARG`, wrong owner or unavailable display/ordinary shutdown interlock `ESP_ERR_INVALID_STATE` (wrist request rejection `ESP_FAIL`). Diagnostic logging functions need only the owner task. Touch and wrist hardware changes are asynchronous: inspect `hardware::cst9217::get_status()` or `hardware::bhi260ap::get_status()` for actual applied state/errors. Source gates default enabled; the compatibility offscreen preference is initialized by the application. Button/wrist gating filters future UI enqueues and purges already queued disabled ordinary input; core events still have dispatch-time semantics. Motion feature changes and CPU wake behavior are governed by the underlying driver and PowerService. Subscriptions are separate: subscribe to receive information, not to enable hardware or wake the display. To receive touch or a long gesture while keeping the display dark, retain offscreen scanning and change the default touch-wake decision in `application/DisplayPolicy.cpp`. Calling `display::wake()` or `display::sleep()` remains entirely application policy in normal operation.

## Per-contact capture and consumption

```cpp
bool on_event(const UIEvent &e) {
    if (const auto *p = e.get_if<::events::TouchPressed>()) {
        // Reserve a contact in a custom gesture region before LVGL sees it.
        if (p->y < 30) return true;
    }
    if (const auto *swipe = e.get_if<event::Swipe>()) {
        // Implement your own behavior here, e.g. select an EEZ screen.
        // An exclusive swipe requires early capture, not just this return.
        (void)swipe;
    }
    return false;
}
```

This is an illustrative handler; do not install it as an additional definition or infer any navigation policy. Subscribe globally or in the owning static screen class. For each valid observed report the subscribed global handler runs first, then an unconsumed eligible subscribed screen handler. `true` on raw press captures the complete contact; `true` on raw move/release or a live gesture cancels any remaining native interaction using `lv_indev_reset` (no synthetic release/click). The application continues to receive raw events for a captured contact; subsequent `false` does not give it back to LVGL. Earlier native widget actions already fired cannot be undone. In default passthrough mode LVGL sees valid press/move/release immediately after arbitration, and still services its normal native held-pointer reads. A consumed delayed single tap is only an observation: it cannot capture an unrelated later contact or undo a completed click. For exclusive double tap or swipe, capture at the raw press. No buffered replay if a captured gesture turns out not to match.

The original driver core touch events still exist for other core subscribers, but the WatchUI core observer excludes them. WatchUI uses the same bounded 16-report Main snapshot bridge for raw notification, recognition and pointer application, so it does not deliver each raw event twice. Snapshots can coalesce; primary contact replacement, sequence gaps, driver fault/error, invalid coordinates, bridge overflow and touch-source disable cancel/reconcile rather than fabricate physical transitions. Input is primary contact only, not a multitouch API. `TouchCancelled{x,y}` means an observed contact was invalidated; coordinates are last known. A screen that has departed visibility may not receive cancellation; clear screen-local gesture state in `on_exit()` and `on_sleep()`. Shutdown and display fault cancel without additional ordinary input callbacks. No raw touch dispatch after a display fault; initialized headless applications can still use other subscribed events and Always timers. For input before wake/transition completion, global raw events remain available but a new visible screen does not inherit the old contact's events. An observed native `TouchReleased` is not guaranteed after every press; use cancellation/lifecycle and current driver snapshots for reconciliation.

### Wake contact

`Consume` suppresses the original waking contact until release. `ForwardIfHeld` admits only the original observed primary contact with matching sequence, valid coordinates, no loss/error or capture, still held at successful full-frame show, and subsequently valid active-mode report. A tap already released during the blank wake is not replayed. A contact beginning before the screen becomes visible is not treated as an ordinary new visible press; the explicitly admitted held-wake case is the exception for native LVGL only. Screen-specific raw callbacks do not inherit an asleep contact that began without a visible recipient. On wake or selection/visibility change pending gesture recognition is canceled; a waking contact can still provide subsequent raw reports, but its gesture is not reconstructed across the display transition. A sleep/transition initiated while awake cancels the existing native interaction. Explicitly selecting a destination while asleep can preserve the original verified waking-contact identity for forwarding; no contact is invented from the old screen.

## Gesture timing and payloads

| Setting | Default | Contract |
| --- | ---: | --- |
| `tap` / `double_tap` / `long_press` / `swipe` | false | Enable individually. |
| `long_press_ms` | 600 | One stationary held gesture at threshold, or on verified release if service was delayed. |
| `double_tap_ms` | 300 | Maximum interval between qualifying releases (strictly before expiry). |
| `swipe_distance_px` | 60 | Minimum displacement along dominant axis, on release. |
| `tap_tolerance_px` | 15 | Maximum excursion from origin and maximum per-axis proximity for the second tap. |

All durations must be nonzero; swipe distance must be greater than tap tolerance. Short stationary release emits `event::Tap{x,y}` immediately when double tap disabled. With double tap enabled, the first qualifying release is deferred until the window expires (only when single tap also enabled), or a qualifying nearby second release produces `event::DoubleTap{x,y}` instead. A far second press resolves the earlier tap first. A long stationary hold suppresses tap even if long recognition is disabled. `event::LongPress{x,y}` fires at most once per valid contact, excludes tap/swipe afterward. `event::Swipe{start_x,start_y,x,y,direction}` chooses `Left/Right/Up/Down` using dominant axis (ties horizontal). Gesture distances use maximum per-axis displacement, not Euclidean length. A long press does not repeat. Input timestamps are monotonic host observations, not exact physical touch times; if continuity cannot be proven, cancellation is preferred. Gesture configuration and visibility changes discard pending classification. A double-tap-only recognizer does not schedule an expiry-only CPU wake; stale first taps are discarded on the next observation.

BOOT uses debounced GPIO snapshots and observed press/release sequence counts on Main. Short classification (`EventType::ButtonShortPressed` with `::events::ButtonId::boot`) requires an observed known press and release below the configured threshold; long classification is one-shot during a known continuous hold, or on a verified delayed release at/after threshold. Initial held/unknown levels, skipped counters, shutdown, or a changed threshold cancel classification without fabricated edges. The core bus has separate `BootLongPressed` and derived `ButtonShortPressed`; UI projects the former into `ButtonLongPressed{boot}`. The existing core `ButtonLongPressed{power}` and `PowerKeyShortPressed` retain actual PMU semantics. BOOT long is never PowerService confirmation. The hardware `buttons::KeyState.short_sequence/long_sequence` fields still describe POWER only; derived BOOT classifications are best-effort events, not added hardware counters.

## Scheduling, diagnostics and known limits

The existing Main scheduler receives only an outstanding BOOT hold deadline; the WatchUI scheduler receives only pending gesture deadlines, not a compulsory tick. At most two touch reports are drained per owner pass, retaining remaining reports in the original bounded buffer. Global/screen synchronous input callbacks share the existing 16-event-callback budget with asynchronous UI events; reserve room for cancellation if a contact is held. Raw pointer input has priority over queued optional events; sustained bursts can increase optional-event latency. No new task, public timer slots, dynamic gesture allocation or periodic recognizer poll. Existing LVGL held-pointer scheduling is unchanged. The actual hardware can coalesce/drop samples before any software bridge; physical multitouch, exact gesture timing, target stack and current consumption are not proven by host tests. Inspect `events::get_stats()` (`input_records`, `input_callbacks`, `discarded_disabled`, `touch_report_overflows`, FIFO stats) and cached component statuses; these counters measure observed delivery/loss, not physical accuracy.

## Investigate wrist wake without changing the sensor

The driver requests Bosch virtual sensor 67 (wrist tilt) and 52 (step counter). The original pre-8.5 wrist wake failure was resolved by identity remapping and enabling both FIFO interrupt channels; the user confirmed normal battery wrist wake after removing the temporary startup FIFO workaround. Stage 8.6 preserved this configuration and the user confirmed ordinary operation. The pinned Bosch header also lists a separate wake gesture ID 57; that is **not** evidence that it is a compatible substitute. The existing wake policy uses the cached wrist detection sequence, independently of optional queue delivery. A startup enablement log alone does not establish physical detection or IRQ wake, but the separate user-confirmed battery test does establish functional wake in the tested configuration. CPU wake frequency and other IMU axes remain unmeasured.

For optional diagnosis, add this one line in the existing application init, after `policy::init()`:

```cpp
input::set_wrist_diagnostics(true);
```

The `Wrist` log includes state, requested/active/supported masks, generation, wrist sequence/time, FIFO overflow/malformed/drop counts and error. The usual `WatchUI: Display awake` log can be compared with the wrist sequence. If sequence advances while dark but display does not wake, investigate policy/bridge/delivery; if it stays unchanged, this does not distinguish absent detections from pending non-drained FIFO. An explicit `hardware::bhi260ap::request_refresh()` plus its existing completion/error and cached counters can help isolate that distinction if physical testing is desired. Do not start a periodic refresh or continuous accelerometer sampling. `input::log_wrist_status()` prints one cached snapshot. Leave diagnostics disabled for normal use. The original 8.5 diagnostics do not modify hardware. The final approved driver cleanup retains firmware, IDs and rates, applies identity remapping and enables both FIFO interrupt channels. The failed startup FIFO workaround is removed. Normal IRQ-driven service runs in Main independently of the application. Remove temporary application refresh/timer code. See [BHI260AP](../hardware/BHI260AP.md) for the diagnostic evidence, user-confirmed battery wake and possible additional CPU wakes (Stage 9 measurement planned).


## Reconciled activity observer (Stage 8.6)

For policy that must work independently of optional queue delivery, use `input::set_activity_handler(void (*)(const input::Activity &))` from application init. `nullptr` unregisters. The snapshot reports observed/coalesced key, wrist, touch press, charger validity/connected, accepted pointer activity and held state; it is not raw edge history. Initial charger seed and later normal owner passes run after the relevant input processing and before timers. No separate deadline, replay, periodic sampling or shutdown/fault delivery. `input::request_activity_update()` explicitly signals one owner pass, useful for deferred application settings; it does not read hardware or wake the panel. Both APIs return `ESP_ERR_INVALID_STATE` off owner or before application initialization. The default application registers the observer in `DisplayPolicy.cpp`; a custom app can omit it entirely. Continue using typed raw and gesture subscriptions for capture/consumption. See [WatchUI](WatchUI.md) for precise ordering and display transition observer.
