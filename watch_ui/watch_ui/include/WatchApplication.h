#pragma once

#include "Timer.h"
#include "UIEvents.h"

// Application entry points, implemented in application/. All callbacks run
// exclusively on WatchUI. No compulsory application tick or display policy.
namespace watch_ui::application {
    void init();
    bool on_event(const UIEvent &event); // true consumes subscribed event
    void on_timer(TimerId id);
}
