#include "TimerManager.h"
#include "ScreenManager.h"
#include "WatchApplication.h"
#include "watch_ui.h"
#include "PowerService.h"
#include "esp_timer.h"

namespace watch_ui {
namespace {
    timer_detail::Pool pool{};
    bool initialized = false;
    const timer_detail::Owner global_owner{
        [](void *, TimerId id) { application::on_timer(id); }, nullptr, false
    };
    bool allowed() { return is_owner_task() && initialized; }
}
namespace timer_manager {
    void init() { initialized = true; }
    void set_context(bool awake, bool suspended, const timer_detail::Owner *visible) {
        pool.set_context(awake, visible, suspended, esp_timer_get_time());
    }
    int64_t next_deadline() { return pool.next_deadline(); }
    bool dispatch() {
        if (!allowed()) return false;
        bool delivered = false;
        pool.begin_dispatch(esp_timer_get_time());
        for (size_t n = 0; n < timer::capacity; ++n) {
            if (services::power_service::get_status().ui_suspend_requested) break;
            timer_detail::Expiration item{};
            if (!pool.pop_due(esp_timer_get_time(), item)) break;
            // PowerService may change between callbacks; an executing callback
            // is never preempted by this scheduler. Callbacks must be bounded.
            item.owner->callback(item.owner->context, item.id);
            delivered = true;
        }
        return delivered;
    }
}
namespace timer {
    esp_err_t start(TimerId id, uint32_t ms, bool repeat, TimerMode mode) {
        if (!allowed()) return ESP_ERR_INVALID_STATE;
        return pool.start(global_owner, id, ms, repeat, mode, esp_timer_get_time());
    }
    esp_err_t stop(TimerId id) {
        if (!allowed()) return ESP_ERR_INVALID_STATE;
        return pool.stop(global_owner, id);
    }
    esp_err_t restart(TimerId id) {
        if (!allowed()) return ESP_ERR_INVALID_STATE;
        return pool.restart(global_owner, id, esp_timer_get_time());
    }
    bool is_running(TimerId id) { return allowed() && pool.is_running(global_owner, id); }
}
esp_err_t Screen::start_timer(TimerId id, uint32_t ms, bool repeat, TimerMode mode) {
    const auto *o = screen_manager::timer_owner(*this);
    return allowed() && o ? pool.start(*o, id, ms, repeat, mode, esp_timer_get_time()) : ESP_ERR_INVALID_STATE;
}
esp_err_t Screen::stop_timer(TimerId id) {
    const auto *o = screen_manager::timer_owner(*this);
    return allowed() && o ? pool.stop(*o, id) : ESP_ERR_INVALID_STATE;
}
esp_err_t Screen::restart_timer(TimerId id) {
    const auto *o = screen_manager::timer_owner(*this);
    return allowed() && o ? pool.restart(*o, id, esp_timer_get_time()) : ESP_ERR_INVALID_STATE;
}
bool Screen::is_timer_running(TimerId id) const {
    const auto *o = screen_manager::timer_owner(*this);
    return allowed() && o && pool.is_running(*o, id);
}

}
