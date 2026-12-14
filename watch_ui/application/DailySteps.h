#pragma once

#include <stdint.h>

namespace watch_ui::application::daily_steps {
    // WatchUI owner only. Reconcile cached sensor and local date; no hardware I/O.
    void update();
    // Reconcile before returning, including after a local date change.
    uint32_t get_steps();
}
