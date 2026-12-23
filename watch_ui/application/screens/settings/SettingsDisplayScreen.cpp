#include "SettingsDisplayScreen.h"
#include "UiHelpers.h"
#include "Navigation.h"
#include "WatchSettings.h"
#include "screens.h"
#include <algorithm>

namespace watch_ui::application {
    namespace {
        void refresh(){
            const auto settings = watch_ui::get_settings();
            
            ui_helpers::set_text(objects.settings_display_brightness_value, settings.brightness_percent, "%");
            ui_helpers::set_bar(objects.settings_display_brightness_slider, settings.brightness_percent);

            ui_helpers::set_text(objects.settings_display_charging_brightness_value, settings.charging_brightness_percent, "%");
            ui_helpers::set_bar(objects.settings_display_charging_brightness_slider, settings.charging_brightness_percent);

            ui_helpers::set_text(objects.settings_display_info_timeout_value, settings.info_timeout_ms/1000, "s");

            ui_helpers::set_text(objects.settings_display_main_timeout_value, settings.main_timeout_ms/1000, "s");
        }
    }

    void SettingsDisplayScreen::init(){
        lv_obj_add_event_cb(objects.settings_display_brightness_slider, brightness_changed_cb, LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_add_event_cb(objects.settings_display_charging_brightness_slider, charging_brightness_changed_cb, LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_add_event_cb(objects.settings_display_info_timeout_plus, info_timeout_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_display_info_timeout_minus, info_timeout_cb, LV_EVENT_CLICKED, nullptr );
        lv_obj_add_event_cb(objects.settings_display_main_timeout_plus, main_timeout_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_display_main_timeout_minus, main_timeout_cb, LV_EVENT_CLICKED, nullptr );
    }

    void SettingsDisplayScreen::on_enter(){
        refresh();
    }

    esp_err_t SettingsDisplayScreen::on_back() {
        return navigation::show(SCREEN_ID_SETTINGS);
    }

    void SettingsDisplayScreen::brightness_changed_cb(lv_event_t *event){
        auto *slider = static_cast<lv_obj_t *>(lv_event_get_current_target(event));
        const auto value = lv_slider_get_value(slider);
        ui_helpers::set_text(objects.settings_display_brightness_value, value, "%");
        auto settings = watch_ui::get_settings();
        settings.brightness_percent = value;
        watch_ui::set_settings(settings);
    }

    void SettingsDisplayScreen::charging_brightness_changed_cb(lv_event_t *event){
        auto *slider = static_cast<lv_obj_t *>(lv_event_get_current_target(event));
        const auto value = lv_slider_get_value(slider);
        ui_helpers::set_text(objects.settings_display_charging_brightness_value, value, "%");
        auto settings = watch_ui::get_settings();
        settings.charging_brightness_percent = value;
        watch_ui::set_settings(settings);
    }

    void SettingsDisplayScreen::info_timeout_cb(lv_event_t *event){
        auto *button = static_cast<lv_obj_t *>(lv_event_get_current_target(event));

        auto settings = watch_ui::get_settings();
        int64_t timeout = settings.info_timeout_ms;

        if(button == objects.settings_display_info_timeout_plus) timeout += 5000;
        else if(button == objects.settings_display_info_timeout_minus) timeout -= 5000;
        else return;

        settings.info_timeout_ms = std::clamp<int64_t>(timeout, 5000, 60000);
        ui_helpers::set_text(objects.settings_display_info_timeout_value, settings.info_timeout_ms / 1000, "s");
        watch_ui::set_settings(settings);
    }

    void SettingsDisplayScreen::main_timeout_cb(lv_event_t *event){
        auto *button = static_cast<lv_obj_t *>(lv_event_get_current_target(event));

        auto settings = watch_ui::get_settings();
        int64_t timeout = settings.main_timeout_ms;

        if(button == objects.settings_display_main_timeout_plus) timeout += 5000;
        else if(button == objects.settings_display_main_timeout_minus) timeout -= 5000;
        else return;

        settings.main_timeout_ms = std::clamp<int64_t>(timeout, 5000, 60000);
        ui_helpers::set_text(objects.settings_display_main_timeout_value, settings.main_timeout_ms / 1000, "s");
        watch_ui::set_settings(settings);
    }
}
