#pragma once
#include "Navigation.h"
#include "TimerPool.h"

namespace watch_ui::screen_manager {
    esp_err_t init(); // after ui_init(), before app init
    void finish_registration();
    bool apply_selection(bool rendering); // one pending request at safe boundary
    void prepare_wake();
    void before_sleep();
    void fault();
    void set_context(bool awake, bool suspended);
    // Called only outside LVGL callbacks, after service. Timeout/error is fatal
    // to the display controller, not an invented successful completion.
    esp_err_t reconcile(bool &became_ready);
    bool ready();
    bool has_pending();
    bool will_change_selection();
    int64_t deadline();
    const timer_detail::Owner *timer_owner(const Screen &screen);
    esp_err_t set_subscription(const Screen &screen, EventType type, bool enabled);
    bool subscribed(const Screen &screen, EventType type);
    bool dispatch(const UIEvent &item, bool *consumed = nullptr);
    // Selected controller only, after global activity and before timers.
    void dispatch_activity(const input::Activity &activity);
}
