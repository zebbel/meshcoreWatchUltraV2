#pragma once
#include "Screen.h"
#include "lvgl.h"

namespace watch_ui::application {
    class SettingsInputScreen : public Screen {
        private:
            static void touch_wake_cb(lv_event_t *event);
            static void wrist_wake_cb(lv_event_t *event);
            static void double_tap_cb(lv_event_t *event);
        public:
            void init() override;
            void on_enter() override;
            esp_err_t on_back() override;
    };
}
