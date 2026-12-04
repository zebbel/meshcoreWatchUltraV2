#pragma once

#include "WatchApplication.h"
#include "Display.h"
#include "UIEvents.h"
#include <stdint.h>

namespace watch_ui::application {
    // Subscribed notifications, on the WatchUI task even while the panel sleeps.
    // Return true to consume; screen propagation is added in 8.4. This does
    // not cancel an LVGL pointer interaction (8.5 gesture arbitration).
    bool on_event(const UIEvent &event);

    // Temporary loss-resistant default policy/deadline shim, independent of
    // optional raw-event delivery. The snapshot bridge reconciles wake input
    // and accepted LVGL pointer activity even if either event queue drops.
    // All hooks run on the owner and are bounded/nonblocking. Timer migration
    // and later lifecycle/input integration replace this shim incrementally.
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
