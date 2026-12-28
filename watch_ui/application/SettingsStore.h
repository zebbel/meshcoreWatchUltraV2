#pragma once
#include "WatchSettings.h"
#include "Timer.h"

namespace watch_ui::application::settings_store {
    const Settings &current(); // Owner-only; do not retain across callbacks.
    void prepare_usb_storage(); // Owner-only; acknowledge a pending USB settings request.
    bool on_timer(TimerId id); // Reserved timer for failed SD release only.
}
