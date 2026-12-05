#pragma once

#include <stdint.h>

namespace scheduler {
    // Main-only, before EventBus initialization or worker creation.
    void init();
    // Monotonic time since boot, in microseconds. Task context.
    int64_t now_us();
    // Main-only: submit an absolute deadline during each layer-loop pass.
    // The earliest submitted deadline wins; requests expire at wait().
    void request_deadline(int64_t deadline_us);
    // Task-safe wake request; coalesces repeated requests. Not ISR-safe.
    void wake();
    // ISR-only, non-IRAM GPIO service; initialize before enabling IRQs.
    void wake_from_isr();
    // Boot-local diagnostic counters (modulo 2^32); Main-only snapshot.
    // Task/ISR counters are synchronized, not a simultaneous event trace.
    struct WakeDiagnostics {
        uint32_t task_wakes = 0;
        uint32_t isr_wakes = 0;
        uint32_t task_coalesced = 0;
        uint32_t isr_coalesced = 0;
        uint32_t deadline_requests = 0;
        uint32_t passes = 0;
        uint32_t indefinite_waits = 0;
        uint32_t timed_waits = 0;
        uint32_t signaled = 0;
        uint32_t timed_out = 0;
        uint32_t pending_work = 0;
        uint32_t due_deadline = 0;
        uint32_t late_deadline = 0;
    };
    WakeDiagnostics get_diagnostics();
    // Main-only, after layer work and EventBus dispatch.
    void wait(bool work_pending);
}
