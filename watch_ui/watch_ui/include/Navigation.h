#pragma once
#include "Screen.h"
#include "lvgl.h"

namespace watch_ui::navigation {
    using ScreenId = int32_t;
    constexpr ScreenId none = 0;
    // Explicit generated screen object; registration only during app init.
    esp_err_t register_screen(ScreenId id, lv_obj_t *object, Screen &screen);
    // Deferred latest-wins selection; does not wake the display. Valid EEZ IDs
    // are supported even if the application has not attached a Screen class.
    esp_err_t show(ScreenId id);
    // Owner-only queries (return none/false off owner).
    ScreenId selected();
    ScreenId previous(); // Last committed selection, or none before the first change.
    ScreenId requested(); // pending latest target, otherwise selected
    ScreenId visible();
    bool is_transitioning();
}
