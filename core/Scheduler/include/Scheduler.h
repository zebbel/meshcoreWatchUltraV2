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
    // Main-only, after layer work and EventBus dispatch.
    void wait(bool work_pending);
}
