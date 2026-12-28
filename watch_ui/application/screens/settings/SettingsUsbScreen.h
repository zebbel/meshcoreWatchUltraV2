#pragma once
#include "Screen.h"
#include "MeshCoreApp.h"
#include "lvgl.h"

namespace watch_ui::application{
    class SettingsUsbScreen : public Screen{
        private:
            bool refresh_pending = true;
            static void auto_cb(lv_event_t *event);
            static void action_cb(lv_event_t *event);
        public:
            void init() override;
            void on_enter() override;
            esp_err_t on_back() override;
            void on_wake() override;
            bool on_event(const UIEvent &event) override;
            void on_activity(const input::Activity &activity) override;
    };
}
