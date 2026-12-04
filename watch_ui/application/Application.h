#pragma once

#include "WatchApplication.h"
#include "Display.h"
#include <stdint.h>

namespace watch_ui::application {
    // Temporary Stage 8.1 input/deadline bridge. It carries the same observed
    // changes as the pre-redesign policy, not the complete Stage 8 event API.
    // All hooks are owner-task-only, bounded and nonblocking. Replace this
    // bridge with event subscriptions and application timers in 8.2/8.3.
    struct PolicyInput {
        bool key = false;            // BOOT press / POWER short / confirmation hint
        bool wrist = false;
        bool touch_press = false;    // observed touch press sequence changed
        bool charger_valid = false;
        bool charger_connected = false;
        bool touch_activity = false; // accepted LVGL pointer change
        bool pointer_held = false;   // accepted pointer, not a suppressed wake contact
    };
    void update_policy(const PolicyInput &input);
    int64_t next_policy_deadline_us(); // absolute monotonic time, -1 means no deadline
    void display_changed(const display::Status &status); // applied state transition

    namespace policy {
        void init(); // apply user defaults; does not decide startup visibility
    }
}
