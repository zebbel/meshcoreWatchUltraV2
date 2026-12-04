# WatchUI event delivery — Stages 8.2, 8.4 and 8.5

[WatchUI](WatchUI.md) · [Application development](ApplicationDevelopment.md) · [UIEvents.h](../../watch_ui/watch_ui/include/UIEvents.h) · [Core EventBus](../core/EventBus.md) · [Living specification](../WATCH_UI_STAGE8.md)

## Use the event API from the application

`watch_ui::events` is the optional UI subscription API, distinct from the existing global `::events` system bus. Add subscriptions in `watch_ui/application/Application.cpp` and implement its existing global `on_event` hook. For example, to react to MeshCore messages and keep a battery display updated, without automatically waking the panel:

```cpp
#include "Application.h"
#include "AXP2101.h"

namespace watch_ui::application {
    void init() {
        policy::init(); // retain the initial display settings/policy
        events::subscribe(EventType::MessageReceived);
        events::subscribe(EventType::BatteryStatusChanged);
        events::subscribe(EventType::Overflow);
        display::wake(); // retain the current startup visibility decision
    }

    bool on_event(const UIEvent &e) {
        if (const auto *message = e.get_if<::events::MessageReceived>()) {
            // Look up message->message_id through MeshCore's public API.
            // Call display::wake() here ONLY if your policy wants it.
            (void)message;
            return true;
        }
        if (e.type() == EventType::BatteryStatusChanged ||
            e.type() == EventType::Overflow) {
            const auto battery = hardware::axp2101::get_battery_state();
            // Reconcile current valid data. No LVGL service while asleep.
            (void)battery;
        }
        return false;
    }
}
```

This is an illustrative replacement for `init` and the empty `on_event` in `Application.cpp`; retain the static screen registrations, `on_timer()` and the existing display policy unless intentionally changing them. It is not another firmware entry point. Global callbacks execute on the existing WatchUI task even when the display is asleep, or headless after successful application initialization. Return `true` to consume; an unconsumed event can reach its captured, still-visible subscribed screen in 8.4. Screen callbacks and per-instance subscriptions are described in [Screens](Screens.md). Stage 8.5 routes raw touch and live gesture callbacks before native pointer interaction; true captures/cancels the remaining contact. Delayed taps are observational. See [Input](Input.md) for exact semantics. No default subscriptions or message wake behavior are added by 8.2. The current initial application's loss-resistant `input::Activity`, accepted-pointer activity, optional synchronous `display::set_transition_handler` observer and application-owned inactivity timer remain independent of optional event delivery; edit `DisplayPolicy.cpp` if changing the existing default wake/timeout behavior. Subscriptions alone do not enable/disable physical hardware or change this existing application policy.

## Public API

| Signature | Contract |
|---|---|
| `esp_err_t events::subscribe(EventType type)` | Owner task only; idempotent, initially empty mask. |
| `esp_err_t events::unsubscribe(EventType type)` | Owner only; idempotent, discards pending global recipient for that type, preserving any screen recipient; no replay on resubscribe. |
| `bool events::is_subscribed(EventType type)` | Task-safe; invalid type is false. |
| `events::Stats events::get_stats()` | Task-safe cached diagnostics; no I/O. |
| `UIEvent::type()` | EventType derived from its typed `std::variant` payload. |
| `UIEvent::get_if<T>()` | `const T*` valid only while the copied event remains alive, null for a different payload. |
| `UIEvent::received_at_us` | Monotonic host observation/bridge receipt time; raw touch uses report timestamp, due gestures use dispatch time; not physical edge time. |

Subscription mutation returns `ESP_ERR_INVALID_STATE` from a different task, `ESP_ERR_INVALID_ARG` for invalid event type (including Count), otherwise `ESP_OK`. None of these APIs are ISR-safe. No automatic replay at subscription time: query current snapshots during initialization, on activation/wake and on loss. The system bus selects subscribers at dispatch time, so an upstream queued event may be observed at the UI bridge after a new subscription; the UI queue does not synthesize or replay previous observations. No callback under a bridge lock; display requests remain deferred. Callbacks must be bounded and nonblocking. Subscription updates inside a callback take effect for following events.

## Event inventory and capture path

For core payloads, use the existing global `::events` namespace. Additional UI-only payloads live in `watch_ui::event`. Enum labels match type names. F = ordered FIFO; S = replaceable latest-value slot; R = out-of-band reconciliation notice; I = synchronous bounded input arbitration. All occurrence events are best effort; snapshot data/command results remain authoritative.

| EventType | Payload / authoritative data | Path / storage |
|---|---|---|
| ButtonPressed, ButtonReleased | `button` (`::events::ButtonId::boot/power`); buttons cached state | Core / F |
| ButtonLongPressed | `button`; POWER PMU or derived BOOT (projected from distinct core BootLongPressed) | Core / F |
| ButtonShortPressed | `button=boot`; derived valid BOOT short hold | Core / F |
| PowerKeyShortPressed | Empty; PMU short-key classification | Core / F |
| TouchPressed, TouchMoved, TouchReleased | `x,y` primary-contact observations (also wake-only scans); CST9217 cached state | I / report bridge |
| TouchCancelled | `event::TouchCancelled{x,y}`, invalidated contact, last coordinates | I |
| Tap, DoubleTap, LongPress | `event::Tap/DoubleTap/LongPress{x,y}` | I / gesture deadlines |
| Swipe | `event::Swipe{start_x,start_y,x,y,direction}` | I / release |
| WristTilt | Empty; observed detection, not a guarantee of wrist motion | Core / F |
| MotionStatusChanged | `revision`; BHI260AP cached state | Core / S |
| MotionOrientationChanged | `revision`; orientation validity/value changes | Main snapshot / S |
| MotionStationary, MotionSignificant | `sequence`; latest observed counter change, may represent multiple observations | Main snapshot / F |
| ChargerConnected, ChargerDisconnected | Empty; normal charger indication, not conservative shutdown interlock | Core / F |
| BatteryStatusChanged | Empty; compare valid/status/percentage/voltage/charging/presence fields, not sample timestamp | Main snapshot / S |
| MessageReceived | `message_id`; independent message lookup | Core / F |
| MessageInboxChanged, MeshCoreStateChanged, MeshCoreDataChanged | `revision`; current inbox/application/dataset getters | Core / S |
| MeshCoreCommandCompleted | `command_id`; bounded result ledger (may expire) | Core / F |
| MeshCoreReady, SystemReady | Empty; readiness hints; consult actual status/barrier | Core / F |
| GpsFixAcquired, GpsFixLost | Empty; GPSService usable-position change | Core / F |
| GpsStatusChanged | `revision`; current GPSService status | Core / S |
| BluetoothLinkChanged | `connection_generation`, `connected`, `authenticated`, `pairing_available`; logical usable link, not raw RF edge | Core producer / F |
| ShutdownConfirmation | `sequence`; confirmation hint only, does not initiate shutdown | Main snapshot / F |
| PowerStatusChanged | `revision`; PowerService status | Main snapshot / S |
| DisplayTransition | `display::Status status`; observed applied state change including fault, not necessarily current at delivery | Owner / F |
| DisplayStatusChanged | `revision`; current requested/applied display/brightness/error/hold status | Owner / S |
| Overflow | Empty; get diagnostics and reconcile authoritative snapshots | R |

Motion events depend on enabled/supported sensor features. The initial defaults request wrist and step count; subscribing does not start orientation/stationary/significant sensors. The wrist-wake hardware issue predates Stage 8; it is not fixed or physically validated; opt-in diagnostics in [Input](Input.md). For Bluetooth, the producer reports generation and availability/authentication changes only. A PIN value is never queued or logged; a repeated PIN action that leaves availability unchanged is not a new availability event. If the pairing UI needs the current PIN, explicitly read `hardware::bluetooth::get_status()` in task context and check connection generation and nonzero active PIN. That existing getter takes the Bluetooth data mutex (can wait); no automatic calls from this bridge. Do not retain obsolete PINs or log them. Add Bluetooth to the application's component dependencies when using its header directly. MeshCore's companion snapshot is an alternative for non-sensitive link state. See [Bluetooth](../hardware/Bluetooth.md).

## Bounded delivery and recovery

```mermaid
flowchart TD
  B[Existing EventBus / Main dispatch] --> F[Subscription filter]
  S[Main cached snapshot comparisons] --> F
  D[Owner display status] --> F
  F --> Q[64 ordered FIFO records]
  F --> L[9 independent latest-value slots]
  Q --> O[WatchUI owner / at most 16 callbacks per pass]
  L --> O
  R[Coalesced overflow notice] --> O
  O --> A[Global application on_event]
  A --> N[Unconsumed / captured visible screen]
  M[Separate 16-report mandatory pointer / safety bridge] --> I[Owner raw / gesture arbitration before pointer]
  I --> A
  I --> P[Owner policy, pointer reconciliation, shutdown]
```

One existing core registry slot is used by `::events::subscribe_all`; other typed subscriptions retain their existing contract, core capacity 64 and dispatch limit 16 unchanged. UI FIFO drops newest on full, preserving accepted edge order. Nine independent status slots are latest-wins by type and do not consume FIFO capacity. FIFO and status delivery alternate when both pending; statuses use round-robin selection. No strict chronological order is promised across independent producers/status slots. Stage 8.5 excludes duplicate core touch events from the UI queue and delivers raw/gesture observations synchronously before corresponding native pointer interaction. Other core subscribers retain the original touch hints. At most two reports per owner pass, sharing 16 callbacks with queued delivery; input priority may delay optional FIFO work. No extra task, heap allocation or periodic poll; enqueue only signals the owner on transition from no pending work to work. A backlog reschedules through the existing notification/deadline wait. At most one overflow notice per owner pass, within the same 16-callback budget. The main pointer buffer still cancels/resynchronizes on its own overflow independently of UI event loss. Hardware itself may coalesce/drop samples before either queue.

| Stats field | Meaning |
|---|---|
| `accepted` | Subscribed successfully enqueued edge/status publications, including latest-value replacements. |
| `delivered` | Delivered records (at least one callback), including synthetic overflow notices; one record may invoke both handlers. |
| `input_records`, `input_callbacks` | Synchronously delivered raw/gesture records and individual callbacks (separate from FIFO accepted/delivered). |
| `discarded_disabled` | Pending ordinary input purged on logical source disable. |
| `coalesced` | Intentional status-slot replacements, not edge loss. |
| `dropped_full` | Subscribed FIFO events rejected on full. |
| `discarded_unsubscribed` | Records without any recipient purged on unsubscribe or screen visibility change. |
| `discarded_shutdown` | Pending/new subscribed records discarded during forced suspension. |
| `core_rejected_full` | Global upstream EventBus rejected-full count last observed in Main, may include events unrelated to UI. |
| `touch_report_overflows` | Episodes of overflow in separate mandatory pointer-report bridge. |
| `pending`, `status_pending`, `high_watermark` | FIFO depth, occupied status slots, maximum FIFO depth. |
| `reconciliation_pending` | Subscribed coalesced overflow/recovery notice waiting. |
| `suspended`, `core_observer_installed` | Delivery hold and registration success. |

On an `Overflow` callback, inspect stats, use getters to refresh state and recover available inbox/command results; do not generate fake button/touch transitions or loop attempting to replay missed edges. Without a subscription, read diagnostics on demand. Forced shutdown takes precedence over optional callbacks: discard pending records, suppress newly arriving ones until recovery, and deliver reconciliation if subscribed. The optional synchronous applied display-transition observer replaces the transitional policy hook in 8.6; it can observe forced state changes but cannot override shutdown. No UI event automatically triggers a display wake. Display state and PowerService transaction acknowledgements remain independent of UI event delivery.

## Resource and validation status

Record size is compile-time bounded to 32 bytes. Host GCC measured 32 bytes per record and 2,552 bytes for the Stage 8.4 queue including FIFO, nine slots, recipient bookkeeping, masks and counters (2,336 bytes record storage; 80 B larger than 8.3). Stage 8.5 host queue size is 2,576 bytes (+24 B diagnostic counters), record size remains 32 bytes. Target ABI size, stack high-water marks, power/latency and native NimBLE behavior are not measured here. See [validation](../history/Validation.md) and [living specification](../WATCH_UI_STAGE8.md). No generated EEZ files or third-party pins are changed.

## Stage 8.4 recipient routing

Producer filtering uses the union of global and currently visible screen subscriptions. One byte of recipient flags per FIFO/status record captures eligibility at UI bridge enqueue. Removing a subscription or departing visibility removes its recipient from all pending records (including overflow), retaining independent global deliveries. A captured screen delivery is rechecked after the global callback, including subscription removal/re-add and pending selection changes. Screen subscriptions persist while inactive but cannot themselves wake WatchUI. Two handlers per record are possible; raw/gesture callbacks and queued callbacks share the 16-callback limit. Reserve room for both handlers before popping another queued record and for a possible context cancellation while held. No stale screen recipient is reassigned to another screen. Core EventBus publication-to-bridge latency still means an earlier upstream event may arrive after a new subscription/selection. Do not use the bridge receipt timestamp as physical touch time. See [Screens](Screens.md).
