#pragma once

#include "Screen.h"
#include "PowerService.h"
#include "lvgl.h"

namespace watch_ui::application {
    // All widgets belong to the EEZ export. This controller owns only behavior.
    class ShutdownScreen final : public Screen {
    public:
        void init() override;
        void on_enter() override;
        void on_wake() override;
        void on_exit() override;
        bool open(const services::power_service::Status &status);
        void close();
        void refresh(const services::power_service::Status &status);
        bool active() const { return active_; }
        bool in_progress() const { return requested_; }
        bool failed() const { return failed_; }

    private:
        static void confirm_cb(lv_event_t *event);
        static void cancel_cb(lv_event_t *event);
        bool accepts_input() const;
        void confirm();
        void present(const char *message, bool confirm_enabled, bool cancel_enabled);
        bool ready_ = false, active_ = false, requested_ = false, failed_ = false;
        uint32_t previous_transaction_ = 0;
    };
}
