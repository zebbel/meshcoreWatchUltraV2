#pragma once
#include "Screen.h"
#include "lvgl.h"

namespace watch_ui::application {
    class SettingsDisplayScreen : public Screen {
        private:
            static void brightness_changed_cb(lv_event_t *event);
            static void charging_brightness_changed_cb(lv_event_t *event);
            static void info_timeout_cb(lv_event_t *event);
            static void main_timeout_cb(lv_event_t *event);
        public:
            void init() override;
            void on_enter() override;
            esp_err_t on_back() override;
    };
}
