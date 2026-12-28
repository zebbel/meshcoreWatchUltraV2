#pragma once
#include "Navigation.h"
#include "Screen.h"

namespace watch_ui::application {
    class SettingsScreen : public Screen {
        public:
            void init() override;
            esp_err_t on_back() override;

        private:
            static void display_button_cb(lv_event_t *event);
            static void input_button_cb(lv_event_t *event);
            static void gps_button_cb(lv_event_t *event);
            static void usb_button_cb(lv_event_t *event);
    };
}
