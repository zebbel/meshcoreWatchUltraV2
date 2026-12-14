#pragma once

#include "WatchApplication.h"
#include "WatchSettings.h"
#include "Navigation.h"

namespace watch_ui::application{
    // The application keeps the framework hooks in Application.cpp small and
    // delegates the actual state machine to the policy/controller module.
    namespace policy{
        void init();
        bool on_event(const UIEvent &event);
        bool on_timer(TimerId id);
        // Captured before selecting Shutdown, transferred to its controller
        // on entry. A missing page means there was no admitted confirmation.
        struct ShutdownReturnContext {
            navigation::ScreenId page = navigation::none;
            bool awake = false;
        };
        ShutdownReturnContext take_shutdown_return();
        esp_err_t return_from_shutdown(const ShutdownReturnContext &context, bool timed_out = false);
    }
}
