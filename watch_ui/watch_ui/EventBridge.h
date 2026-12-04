#pragma once
#include "UIEvents.h"
#include "AXP2101.h"
#include "BHI260AP.h"
#include "PowerService.h"

namespace watch_ui::event_bridge {
    // Main-only startup, before Startup barrier. Registration uses one core slot.
    void init();
    // Main-only cached snapshot comparison, no additional I/O or periodic polling.
    void sample(const hardware::axp2101::BatteryState &battery,
                const hardware::bhi260ap::Status &motion,
                const services::power_service::Status &power);
    void touch_overflow(); // Main detects loss in mandatory pointer bridge
    // Called from Main and WatchUI; subscriptions are checked before enqueue.
    void post(EventPayload payload);
    // Owner-only. No application callback while a shutdown suspension is pending/held.
    void suspend(bool value);
    void set_screen_subscriptions(uint64_t mask, bool new_recipient);
    bool dispatch(size_t budget = events::dispatch_budget); // queued callbacks
    // Owner-only synchronous input arbitration, current recipients, no FIFO replay.
    bool dispatch_input(const UIEvent &item, size_t &callbacks, bool allow_screen);
    void drop_disabled_input();
    bool has_work();
}
