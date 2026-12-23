#include "SettingsInputScreen.h"
#include "UiHelpers.h"
#include "Navigation.h"
#include "WatchSettings.h"
#include "screens.h"

namespace watch_ui::application {
    namespace {
        void refresh(){
            const auto settings = watch_ui::get_settings();

            ui_helpers::set_switch(objects.settings_input_touch_wake_switch, settings.touch_wake);
            ui_helpers::set_switch(objects.settings_input_wrist_wake_switch, settings.wrist_wake);
            ui_helpers::set_text(objects.settings_input_double_tap_value, settings.double_tap_ms, "ms");
        }
    }

    void SettingsInputScreen::init(){
        lv_obj_add_event_cb(objects.settings_input_touch_wake_switch, touch_wake_cb, LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_add_event_cb(objects.settings_input_wrist_wake_switch, wrist_wake_cb, LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_add_event_cb(objects.settings_input_double_tap_minus, double_tap_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_input_double_tap_plus, double_tap_cb, LV_EVENT_CLICKED, nullptr );
    }

    void SettingsInputScreen::on_enter(){
        refresh();
    }

    esp_err_t SettingsInputScreen::on_back() {
        return navigation::show(SCREEN_ID_SETTINGS);
    }

    void SettingsInputScreen::touch_wake_cb(lv_event_t *event){
        auto *obj = lv_event_get_target_obj(event);
        bool enabled = lv_obj_has_state(obj, LV_STATE_CHECKED);
        auto settings = watch_ui::get_settings();
        settings.touch_wake = enabled;
        watch_ui::set_settings(settings);
    }

    void SettingsInputScreen::wrist_wake_cb(lv_event_t *event){
        auto *obj = lv_event_get_target_obj(event);
        bool enabled = lv_obj_has_state(obj, LV_STATE_CHECKED);
        auto settings = watch_ui::get_settings();
        settings.wrist_wake = enabled;
        watch_ui::set_settings(settings);
    }

    void SettingsInputScreen::double_tap_cb(lv_event_t *event){
        auto *button = static_cast<lv_obj_t *>(lv_event_get_current_target(event));

        auto settings = watch_ui::get_settings();
        int64_t value = settings.double_tap_ms;

        if(button == objects.settings_input_double_tap_plus) value += 10;
        else if(button == objects.settings_input_double_tap_minus) value -= 10;
        else return;

        settings.double_tap_ms = value;
        ui_helpers::set_text(objects.settings_input_double_tap_value, settings.double_tap_ms, "ms");
        watch_ui::set_settings(settings);
    }
}
