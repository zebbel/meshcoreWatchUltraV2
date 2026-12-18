#pragma once
#include "Screen.h"
#include "lvgl.h"


namespace watch_ui::application {
    class SleepGuardScreen : public Screen {
        private:
            static void sleep_enable_switch_cb(lv_event_t *event);
        public:
            void init() override;
            void on_enter() override;
            void on_wake() override;
            bool on_event(const UIEvent &event) override;
    };
}