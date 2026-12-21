#pragma once

#include "Screen.h"

namespace watch_ui::application {
    class PairingScreen : public Screen {
    public:
        void init() override;
        void on_enter() override;
        void on_wake() override;
        void on_exit() override;
        void on_sleep() override;
        esp_err_t on_back() override;
        bool on_event(const UIEvent &event) override;
    };
}
