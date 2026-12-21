#pragma once
#include "Timer.h"
#include "UIEvents.h"
#include "Input.h"

namespace watch_ui {
    // Register a static instance during application::init(). All methods and
    // callbacks are WatchUI-owner-only; instances must outlive the framework.
    class Screen {
    public:
        Screen() = default;
        Screen(const Screen &) = delete;
        Screen &operator=(const Screen &) = delete;
        virtual ~Screen() = default;
        virtual void init() {}
        virtual void on_enter() {}
        virtual void on_exit() {}
        virtual void on_wake() {}
        virtual void on_sleep() {}
        // Called only for a fully visible, awake screen by navigation::back().
        virtual esp_err_t on_back() { return ESP_ERR_NOT_SUPPORTED; }
        // Existing owner-pass snapshot, including while logically selected but
        // asleep/transitioning. Not an input capture hook or periodic tick.
        virtual void on_activity(const input::Activity &) {}
        virtual bool on_event(const UIEvent &) { return false; }
        virtual void on_timer(TimerId) {}
        esp_err_t start_timer(TimerId id, uint32_t ms, bool repeat = false,
                              TimerMode mode = TimerMode::ScreenVisible);
        esp_err_t stop_timer(TimerId id);
        esp_err_t restart_timer(TimerId id);
        bool is_timer_running(TimerId id) const;
        esp_err_t subscribe(EventType type);
        esp_err_t unsubscribe(EventType type);
        bool is_subscribed(EventType type) const;
    };
}
