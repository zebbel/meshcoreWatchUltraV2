#pragma once

namespace startup {
    // Main-only, before creating worker tasks.
    void init();
    // Worker task only before release; blocks without consuming CPU time.
    void wait();
    // Main-only, after all required initialization has succeeded.
    void release();
    // Task-safe readiness query; false before initialization.
    bool is_ready();
}
