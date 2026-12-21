#include "SettingsInputScreen.h"
#include "Navigation.h"
#include "screens.h"

namespace watch_ui::application {
    esp_err_t SettingsInputScreen::on_back() {
        return navigation::show(SCREEN_ID_SETTINGS);
    }
}
