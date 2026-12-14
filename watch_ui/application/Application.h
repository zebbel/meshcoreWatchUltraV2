#pragma once

#include "WatchApplication.h"

namespace watch_ui::application{
    // The application keeps the framework hooks in Application.cpp small and
    // delegates the actual state machine to the policy/controller module.
    namespace controller{
        void init();
        bool on_event(const UIEvent &event);
        bool on_timer(TimerId id);
    }
}
