#pragma once
#include "Screen.h"

namespace watch_ui::application {
    class SettingsGpsScreen : public Screen {
        public:
            esp_err_t on_back() override;
    };
}
