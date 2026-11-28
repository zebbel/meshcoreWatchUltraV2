# Scheduler — milestone 2.3 (dynamic deadlines)

Scheduler controls when Main blocks between layer-loop passes. It is not a separate FreeRTOS task or a replacement for FreeRTOS scheduling. Core initializes Startup, Scheduler and EventBus in that order. The existing main.cpp, Startup and EventBus behavior are preserved from the previous Scheduler delivery.

## API

- `scheduler::init()`: Main only, once, before EventBus or workers. Invalid initialization is fatal.
- `scheduler::now_us()`: monotonic microseconds since boot from ESP-IDF `esp_timer_get_time()`. Independent of RTC/calendar adjustments.
- `scheduler::request_deadline(int64_t deadline_us)`: Main only, submit an absolute monotonic deadline during a layer-loop pass. The earliest request wins. Negative values and INT64_MAX (reserved internally) are invalid. No request means no scheduled work. Requests are consumed at `wait()`; each owner must resubmit its current deadline on every pass, including early wakeups. Store recurring deadlines in the owning component, not Scheduler. No registration table or heap allocation.
- `scheduler::wake()`: task-safe signal, no payload, not ISR-safe. Multiple requests coalesce in a static binary semaphore. EventBus calls this after accepting a publication and releasing its queue lock. Workers needing Main processing first update their synchronized state or mailbox, then signal. Workers do not submit deadlines directly.
- `scheduler::wait(bool work_pending)`: Main only, after dispatch. Pending events or a deadline already due use a one-tick fairness delay. Otherwise wait until a wake signal or the earliest submitted deadline. With no deadline and no work, wait indefinitely (`portMAX_DELAY`). Finite timeouts round up to ticks, cap below `portMAX_DELAY`, and are recomputed on the next pass. Tick phase and task scheduling affect precision; the current 100 Hz tick is 10 ms. Owners check their actual absolute deadline before performing timed work. This is not a hard real-time timer.

## Component example (illustrative, not production hardware code)

```cpp
void loop(){
    if(!enabled) return;
    const int64_t now = scheduler::now_us();
    if(now >= next_sample_us){
        update_cached_state();
        next_sample_us = scheduler::now_us() + 60000000;
    }
    scheduler::request_deadline(next_sample_us);
}
```

Initialize `next_sample_us` in the component. An unrelated event wake must not push the stored deadline forward. When disabled, the component simply stops submitting deadlines. An external change that enables work or changes a deadline must wake Main after updating synchronized state; Main recomputes all requests. A component that needs an initial pass after the startup gate opens must ensure it receives one (the existing SystemReady publication provides the initial wake). Never depend on an implicit periodic fallback.

## Ordering and races

Main executes the layers, releases the startup gate on the first Core pass, dispatches up to 16 events, then consumes the earliest deadline for that pass. A producer can publish before, during or after the pending-depth check: its retained semaphore token prevents a missed wake. Stale tokens can cause one harmless extra pass. The event queue remains the source of truth. Deadline requests and the minimum accumulator are Main-owned, not shared with worker tasks. The one-tick fairness delay is used only for already pending work, not as periodic polling. A deadline expiring during timeout calculation can trigger an immediate next pass. Long finite deadlines beyond the tick timeout range are revisited after the maximum finite wait.

Driver-specific polling, debounce, interrupt wakeup, worker mailboxes and power policy will be integrated with real components. Until ISR-safe wakeup is introduced, any Main-owned device requiring polling must explicitly submit deadlines. Worker tasks own their own waits. No new application task or ISR API is introduced.

## Verification

Source and archive review only; ESP-IDF v6.1.1 target build and watch execution pending. The current layer loops are empty, so after startup and any retained wake token, Main should block indefinitely. Expect EventBus initialization, four foundation lines and `core: Startup barrier released` once. Real deadline timing, cross-task wake and sustained backlog require target verification with actual components. No simulated events, test tasks or test files included.

## Milestone 3.4 update

Scheduler now exposes `wake_from_isr()` for non-IRAM ISR context after initialization, with a binary semaphore give and conditional yield. EventBus publication remains task-only. AXP2101 uses this for GPIO7. See AXP2101.md for pending target verification and event semantics.
