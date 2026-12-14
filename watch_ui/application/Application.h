#pragma once

#include "WatchApplication.h"
#include "WatchSettings.h"
#include "Navigation.h"

namespace watch_ui::application{
    // The application keeps the framework hooks in Application.cpp small and
    // delegates the actual state machine to the policy/controller module.
    namespace policy{
        void init();
        esp_err_t apply_settings(const Settings &next, Settings &accepted);
        bool on_event(const UIEvent &event);
        bool on_timer(TimerId id);
        // Generic modal navigation on the UI owner. Screen controllers own
        // their workflow and decide when leaving is permitted.
        bool is_modal_page(navigation::ScreenId page);
        esp_err_t dismiss_modal(navigation::ScreenId page, bool timed_out = false);
    }
}
