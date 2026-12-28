#include "SettingsScreen.h"
#include "Navigation.h"
#include "screens.h"

namespace watch_ui::application {

    void SettingsScreen::init() {
        lv_obj_add_event_cb(objects.settings_main_display_button, display_button_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_main_input_button, input_button_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_main_gps_button, gps_button_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_main_usb_button, usb_button_cb, LV_EVENT_CLICKED, nullptr);
    }

    void SettingsScreen::display_button_cb(lv_event_t *event){
        navigation::show(SCREEN_ID_SETTINGS_DISPLAY);
    }

    void SettingsScreen::input_button_cb(lv_event_t *event){
        navigation::show(SCREEN_ID_SETTINGS_INPUT);
    }

    void SettingsScreen::gps_button_cb(lv_event_t *event){
        navigation::show(SCREEN_ID_SETTINGS_GPS);
    }

    void SettingsScreen::usb_button_cb(lv_event_t *event){
        navigation::show(SCREEN_ID_SETTINGS_USB);
    }

    esp_err_t SettingsScreen::on_back() {
        return navigation::show(SCREEN_ID_MAIN);
    }
}
