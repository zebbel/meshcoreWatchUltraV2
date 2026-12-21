#pragma once

#include "Screen.h"
#include "Navigation.h"
#include "PowerService.h"

namespace watch_ui::application {
    class ShutdownScreen final : public Screen {
    public:
        void init() override;
        void on_enter() override;
        void on_wake() override;
        esp_err_t on_back() override;
        bool on_event(const UIEvent &event) override;

    private:
        static void confirm_cb(lv_event_t *event);
        static void cancel_cb(lv_event_t *event);
        bool accepts_input() const;
        void confirm();
        void refresh(const services::power_service::Status &status);
        void present(const char *message, bool confirm_enabled, bool cancel_enabled);
        bool ready_ = false, requested_ = false, failed_ = false;
        navigation::ScreenId previous_page_ = navigation::none;
        uint32_t previous_transaction_ = 0;
    };
}
