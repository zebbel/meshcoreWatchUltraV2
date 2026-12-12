#pragma once
#include "UIEvents.h"

namespace watch_ui::application::status_overlay{
    // Owner task only. The EEZ host is never selected by application policy.
    void init();
    void refresh();
    void on_event(const UIEvent &event);
    void set_visible(bool visible);
}
