#pragma once
#include "TimerPool.h"

namespace watch_ui::timer_manager {
    // Owner-only internal integration. No separate task or ISR timer.
    void init();
    void set_context(bool awake, bool suspended, const timer_detail::Owner *visible = nullptr);
    int64_t next_deadline(); // timer_detail::never if no eligible timer
    bool dispatch();        // true if at least one callback ran
}
