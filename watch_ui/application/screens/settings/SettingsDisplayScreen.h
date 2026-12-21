#pragma once
#include "Screen.h"

namespace watch_ui::application {
    class SettingsDisplayScreen : public Screen {
        public:
            esp_err_t on_back() override;
    };
}
