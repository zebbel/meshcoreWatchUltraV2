#pragma once
#include "Screen.h"
#include "MeshCoreApp.h"
#include "lvgl.h"

namespace watch_ui::application{
    class SettingsGpsScreen : public Screen{
        private:
            static void mode_cb(lv_event_t *event);
            static void interval_cb(lv_event_t *event);
            static void timeout_cb(lv_event_t *event);
        public:
            void init() override;
            void on_enter() override;
            esp_err_t on_back() override;
    };
}
