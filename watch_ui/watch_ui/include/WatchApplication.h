#pragma once

#include "Timer.h"

// Compatibility declarations for the hooks implemented in application/.
// All run exclusively on WatchUI. No compulsory application tick.
namespace watch_ui::application {
    void init();
    void on_timer(TimerId id);
}
