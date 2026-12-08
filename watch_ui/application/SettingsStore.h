#pragma once
#include "WatchSettings.h"
#include "Timer.h"

namespace watch_ui::application::settings_store {
    const Settings &current(); // Owner-only; do not retain across callbacks.
    bool on_timer(TimerId id); // Reserved timer for failed SD release only.
}
