#pragma once
#include "Screen.h"
#include "lvgl.h"


namespace watch_ui::application {
    class GPSScreen : public Screen {
        private:
            static void gps_switch_cb(lv_event_t *event);
        public:
            void init() override;
            void on_enter() override;
            void on_wake() override;
            void on_sleep() override;
            void on_exit() override;
            bool on_event(const UIEvent &event) override;
    };
}
