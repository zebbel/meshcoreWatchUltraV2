#pragma once

#include "WatchApplication.h"
#include "Display.h"
#include "Input.h"
#include "WatchSettings.h"

namespace watch_ui::application {
    // Supplied application policy, not a required framework interface.
    // Remove/replace these calls in Application.cpp to implement other policy.
    namespace policy {
        void init();
        bool on_timer(TimerId id);
    }
}
