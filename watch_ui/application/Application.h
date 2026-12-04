#pragma once

#include "WatchApplication.h"
#include "Display.h"
#include "UIEvents.h"
#include <stdint.h>

namespace watch_ui::application {
    // Subscribed notifications, on the WatchUI task even while the panel sleeps.
    // Return true to consume; unconsumed events reach the subscribed visible screen. For raw touch and live gestures, true captures/cancels the remaining native contact.
    bool on_event(const UIEvent &event);

    // Temporary loss-resistant input reconciliation, independent of
    // optional raw-event delivery. The snapshot bridge reconciles wake input
    // and accepted LVGL pointer activity even if either event queue drops.
    // All hooks run on the owner and are bounded/nonblocking. Later
    // lifecycle/input integration replaces this shim incrementally.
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
    void display_changed(const display::Status &status); // applied state transition

    namespace policy {
        void init(); // apply user defaults; does not decide startup visibility
        bool on_timer(TimerId id); // true if handled by default display policy
    }
}
