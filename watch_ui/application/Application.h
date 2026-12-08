#pragma once

#include "WatchApplication.h"
#include "WatchSettings.h"

namespace watch_ui::application {
    class ShutdownScreen;
    ShutdownScreen &get_shutdown_screen(); // Application-owned, UI-owner-only.

    // The application keeps the framework hooks in Application.cpp small and
    // delegates the actual state machine to the policy/controller module.
    namespace policy {
        void init();
        esp_err_t apply_settings(const Settings &next, Settings &accepted);
        bool on_event(const UIEvent &event);
        bool on_timer(TimerId id);
        // Called only by the registered ShutdownScreen on the UI owner.
        void dismiss_shutdown();
        void shutdown_action_changed();
    }
}
