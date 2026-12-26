#pragma once

#include "Screen.h"

namespace watch_ui::application {
    class ActivityScreen : public Screen {
    public:
        void init() override;
        void on_enter() override;
        void on_wake() override;
        esp_err_t on_back() override;
        void on_activity(const input::Activity &activity) override;
    };
}
