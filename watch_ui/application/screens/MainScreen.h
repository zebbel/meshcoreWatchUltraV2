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
        esp_err_t on_back() override;
        bool on_event(const UIEvent &event) override;
        void on_activity(const input::Activity &activity) override;

    private:
        bool ready_ = false;
        bool active_ = false;
        bool tracking_ = false;
        bool captured_ = false;
        enum class DragAxis { undecided, horizontal, vertical };
        DragAxis axis_ = DragAxis::undecided;
        int32_t pitch_ = 0;
        int32_t center_scroll_ = 0;
        int32_t press_x_ = 0, press_y_ = 0, press_scroll_ = 0;
        lv_obj_t *snap_target_ = nullptr;

        void update_scale();
        void scroll_to(int32_t x);
        void normalize(lv_obj_t *slot, bool preserve_position = false);
        void settle();
        void cancel_snap();
        void snap_to(lv_obj_t *slot);
        bool touch_pressed(int32_t x, int32_t y);
        bool touch_moved(int32_t x, int32_t y);
        bool touch_released(int32_t x, int32_t y);
        void on_click(lv_obj_t *button);
        static void snap_step(void *context, int32_t x);
        static void snap_completed(lv_anim_t *anim);
        static void click_cb(lv_event_t *event);
    };
}
