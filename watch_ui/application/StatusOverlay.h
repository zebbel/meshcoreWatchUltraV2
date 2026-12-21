#pragma once
#include "UIEvents.h"

#define COLOR_DISABLED 0x808080
#define COLOR_SEARCHING 0xFFB74D
#define COLOR_FIXED 0x4ADE80

namespace watch_ui::application::status_overlay{
    void init();
    void refresh();
    void on_event(const UIEvent &event);
    // Charging hides the indicators, never the global Back button.
    void set_indicators_visible(bool visible);
    void set_back_visible(bool visible);
}
