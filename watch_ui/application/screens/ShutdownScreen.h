#pragma once

#include "Screen.h"
#include "Application.h"
#include "PowerService.h"
#include "lvgl.h"

namespace watch_ui::application {
    // All widgets belong to the EEZ export. This controller owns the workflow.
    class ShutdownScreen final : public Screen {
    public:
        void init() override;
        void on_enter() override;
        void on_wake() override;
        void on_sleep() override;
        void on_exit() override;
        void on_activity(const input::Activity &activity) override;
        bool on_event(const UIEvent &event) override;
        void on_timer(TimerId id) override;

    private:
        static void confirm_cb(lv_event_t *event);
        static void cancel_cb(lv_event_t *event);
        bool accepts_input() const;
        void confirm();
        void cancel(bool timed_out = false);
        void close();
        void arm_timeout();
        void stop_timeout();
        void refresh(const services::power_service::Status &status);
        void present(const char *message, bool confirm_enabled, bool cancel_enabled);
        bool ready_ = false, active_ = false, requested_ = false, failed_ = false;
        bool pointer_held_ = false;
        policy::ShutdownReturnContext return_context_{};
        uint32_t previous_transaction_ = 0, boot_sequence_ = 0;
    };
}
