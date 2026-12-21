#include "SettingsDisplayScreen.h"
#include "Navigation.h"
#include "screens.h"

namespace watch_ui::application {
    esp_err_t SettingsDisplayScreen::on_back() {
        return navigation::show(SCREEN_ID_SETTINGS);
    }
}
