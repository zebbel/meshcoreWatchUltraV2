#pragma once

#include "WatchApplication.h"
#include "Display.h"
#include "Input.h"
#include "WatchSettings.h"

namespace watch_ui::application {
    // The application keeps the framework hooks in Application.cpp small and
    // delegates the actual state machine to the policy/controller module.
    namespace policy {
        void init();
        bool on_event(const UIEvent &event);
        bool on_timer(TimerId id);
        // Called only by the registered ShutdownScreen on the UI owner.
        void dismiss_shutdown();
        void shutdown_action_changed();
    }
}
