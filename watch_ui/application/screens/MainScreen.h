#pragma once
#include "Screen.h"
#include <lvgl.h>

namespace watch_ui::application {
    class MainScreen : public Screen {
    public:
        void init() override;
        void on_enter() override;
        void on_exit() override;
        void on_wake() override;
        void on_sleep() override;

    private:
        bool ready_ = false;
        bool adjusting_ = false;
        bool active_ = false;

        void update_scale();
        void recycle_edges();
        void center_on(lv_obj_t *slot);
        void settle();
        void on_scroll(lv_event_code_t code);
        void on_click(lv_obj_t *button);
        static void scroll_cb(lv_event_t *event);
        static void click_cb(lv_event_t *event);
    };
}
