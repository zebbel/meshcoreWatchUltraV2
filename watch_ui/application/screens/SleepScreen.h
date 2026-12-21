#pragma once
#include "Screen.h"
#include "lvgl.h"


namespace watch_ui::application {
    class SleepScreen : public Screen {
        private:
            static void sleep_enable_switch_cb(lv_event_t *event);
            static void sleep_reset_button_cb(lv_event_t *event);
        public:
            void init() override;
            void on_enter() override;
            void on_wake() override;
            esp_err_t on_back() override;
            bool on_event(const UIEvent &event) override;
    };
}