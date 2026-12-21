#pragma once
#include "Screen.h"

namespace watch_ui::application {
    class SettingsScreen : public Screen {
    public:
        esp_err_t on_back() override;
    };
}
