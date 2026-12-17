#pragma once
#include "Screen.h"
#include "lvgl.h"

namespace watch_ui::application {
    // Bind EEZ-owned widgets before navigation::register_screen().
    // No generated names are compiled into this controller.
    class SleepDiagnosticsScreen : public Screen {
    public:
        struct Widgets {
            lv_obj_t *enable_switch = nullptr;
            lv_obj_t *reset_button = nullptr;
            lv_obj_t *refresh_button = nullptr;
            lv_obj_t *summary_label = nullptr;
            lv_obj_t *application_locks_label = nullptr;
            lv_obj_t *sdk_locks_label = nullptr;
        };
        void bind(const Widgets &widgets) { widgets_ = widgets; }
        void init() override;
        void on_enter() override;
        void on_wake() override;
        void on_exit() override;
        void on_sleep() override;
        void on_timer(TimerId id) override;
    private:
        Widgets widgets_{};
        unsigned retries_ = 0;
        bool updating_ = false;
        static void event_cb(lv_event_t *event);
        void refresh();
        void refresh_with_retry();
    };
}
