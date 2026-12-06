# Scheduler

[Core](README.md) · [Header](../../core/Scheduler/include/Scheduler.h)

Namespace `scheduler`. Main collects absolute monotonic deadlines during each pass, waits on a binary semaphore, and clears submitted deadlines at wait. Producers coalesce wakes. MeshCore and WatchUI use separate task notifications/deadlines; Scheduler does not service their queues.

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main before EventBus and worker creation. |
| `int64_t now_us()` | Task-context monotonic microseconds since boot. |
| `void request_deadline(int64_t deadline_us)` | Main only; absolute valid deadline, earliest wins for current pass. |
| `void wake()` | Task-safe coalesced signal, not ISR-safe. |
| `void wake_from_isr()` | ISR-only non-IRAM GPIO wake, initialized before interrupts. |
| `void wait(bool work_pending)` | Main only after event dispatch; no wait if ready work/due deadline. |

Stage 9.6 removes the temporary measurement counters and restores the pre-instrumentation Scheduler source exactly. Drivers resubmit current deadlines each pass, not recurring timer registration. Use task wake after mailbox publication. Do not use wall clock for intervals or block while holding locks. [Historical design](../SCHEDULER.md).
