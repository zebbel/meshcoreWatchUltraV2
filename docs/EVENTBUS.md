# EventBus — milestone 2.1

Initial EventBus implementation for meshcoreWatchUltraV2. Target startup verified; runtime event delivery on target remains to be demonstrated. This is documentation only.

## Public API

```cpp
#include "EventBus.h"

void on_button(const events::ButtonPressed &event){
    // Main dispatcher context: bounded work or handoff to owner task only.
    (void)event;
}

// Register from Main after core::init(), outside a callback.
const auto subscription = events::subscribe<events::ButtonPressed>(on_button);
// Check subscription != events::invalid_subscription.

// Any task, not ISR:
const bool accepted = events::publish(events::ButtonPressed{events::ButtonId::boot});
// Check accepted; preserve/retry critical transitions or resynchronize state.

// Main, outside a callback:
events::unsubscribe(subscription);
```

`events::init()` returns void and is a startup-only operation owned by Main. The Scheduler must already be initialized; EventBus handles fatal initialization failure and logs its own initialization. It establishes the dispatcher owner. `events::loop()` dispatches at most 16 events per pass, and is called by `core::loop()`. All subscribers see each accepted event that matches their type and is dispatched while their subscription is active. The registry is evaluated at dispatch time, not publication time. Subscriber ordering is registry slot order, not an API guarantee. Register subscriptions before normal operation. Registration returns a nonzero handle on success, zero on failure; unsubscribe returns false for invalid/stale handles. Neither registration nor removal is allowed inside a callback or from a worker task. Recursive dispatch is rejected. Publishing from callbacks is permitted; those new events wait until another pass. Callbacks must not block, throw, access LVGL or mutate owner-task state directly.

## Storage and concurrency

- One ring of 64 `Event` values, one registry of 32 typed function pointers, no normal-path heap allocation.
- Short ESP-IDF SMP critical sections protect queue storage and statistics; callbacks execute outside the lock. Only Main accesses the registry and dispatch state.
- Accepted events have FIFO order based on lock acquisition/publication. No ordering guarantee across unsynchronized producers before acceptance.
- Queue full rejects newest publication, increments `rejected_full`, returns false. It never evicts accepted events. Periodic Core overflow logging was removed by the user; statistics remain available. `events::stats()` exposes accepted/dispatched/rejected/pending/high-water counts. While dispatch is active, an event may be in flight, so accepted need not equal dispatched + pending until quiescent.
- Rejection is not a delivery guarantee. Hardware publishers must retain/retry important transitions without blocking Main, or define explicit state resynchronization. Touch coalescing/edge buffering and owner-task mailbox policies are future component work; do not blindly retry in a busy loop.
- No ISR publish API: ISR must notify/capture via ISR-safe mechanisms, then its owning task publishes. No direct callbacks from ISR.
- Event definitions are fixed-size values, centrally registered in `Events.h`. Do not add borrowed pointers, variable-length objects or layer implementation dependencies. Review the RAM budget for larger payloads. The initial event types are examples of the agreed convention; their actual publishers and detailed semantics are not implemented. UIEvents is intentionally empty until UI design. Core publishes `SystemReady` once after releasing the Startup barrier. This is informational only; consumers must use the persistent Startup ready bit for synchronization.

## Event selection

Pull current data via owner-provided thread-safe cached getters or snapshots. Publish only discrete occurrences requiring asynchronous notification. Battery percentage, voltage, GPS coordinates, time and connection status are pulled. `BatteryChanged` has been removed from HardwareEvents.h and Events.h by the user; verified in GitHub. GPS fix transitions and touch movement require a demonstrated consumer need. See ARCHITECTURE.md for the full policy.

## Verification

Previous host checks were reported as passed at initial delivery. Do not include automated test files, scripts, mocks or frameworks in source deliveries or the repository. Internal checks outside the repository remain permissible.

Target:

```bash
idf.py build
idf.py -p <PORT> flash monitor
```

Expected startup log: `EventBus: EventBus ready (64 events, 32 subscriptions)` followed by the four existing foundation initialization messages. Production firmware does not publish simulated hardware events or run host tests. Target build and boot passed according to the user-provided serial log; actual target fan-out, ordering, overflow and concurrent runtime delivery are not yet verified. Startup source is prepared in step 2.2, with target verification pending. Step 2.3 adds a Scheduler wake after each accepted publication, outside the queue lock. A rejected publication does not add a wake. FIFO, subscription and dispatch semantics are unchanged. Target verification is pending.

## Milestone 3.4 update

Scheduler now exposes `wake_from_isr()` for non-IRAM ISR context after initialization, with a binary semaphore give and conditional yield. EventBus publication remains task-only. AXP2101 uses this for GPIO7. See AXP2101.md for pending target verification and event semantics.
