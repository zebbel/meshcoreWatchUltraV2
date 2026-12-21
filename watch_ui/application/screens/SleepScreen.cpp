#include "SleepScreen.h"
#include "UiHelpers.h"
#include "SleepDiagnosticsService.h"
#include "Navigation.h"
#include "screens.h"

namespace watch_ui::application {
    namespace {
        void refresh(){
            const auto sleep_status = services::sleep_diagnostics_service::get_status();

            float sleep_percentage = sleep_status.measured_us && sleep_status.consistent ? 100.0f * sleep_status.known_sleep_us / sleep_status.measured_us : 0.0f;
            ui_helpers::set_text(objects.sleep_percentage_value, sleep_percentage, "%");
            ui_helpers::set_bar(objects.sleep_percentage_bar, sleep_percentage);

            ui_helpers::set_minutes_seconds(objects.sleep_measured_time_value, sleep_status.measured_us / 1000000);
            ui_helpers::set_minutes_seconds(objects.sleep_sleep_time_value, sleep_status.known_sleep_us / 1000000);

            const uint64_t outside_sleep_us = sleep_status.measured_us >= sleep_status.known_sleep_us ? sleep_status.measured_us - sleep_status.known_sleep_us : 0;
            ui_helpers::set_minutes_seconds(objects.sleep_outside_sleep_value, outside_sleep_us / 1000000);

            ui_helpers::set_text(objects.sleep_window_value, sleep_status.windows);
        }
    }

    void SleepScreen::init() {
        subscribe(EventType::Swipe);

        lv_obj_add_event_cb(objects.sleep_enable_switch, sleep_enable_switch_cb, LV_EVENT_VALUE_CHANGED, this);
        lv_obj_add_event_cb(objects.sleep_reset_button, sleep_reset_button_cb, LV_EVENT_CLICKED, this);
    }

    void SleepScreen::on_enter(){
        const auto status = services::sleep_diagnostics_service::get_status();

        if (status.enabled) {
            lv_obj_add_state(objects.sleep_enable_switch, LV_STATE_CHECKED);
        } else {
            lv_obj_remove_state(objects.sleep_enable_switch, LV_STATE_CHECKED);
        }

        refresh();
    }

    void SleepScreen::on_wake(){
        refresh();
    }

    esp_err_t SleepScreen::on_back() {
        return navigation::show(SCREEN_ID_MAIN);
    }

    bool SleepScreen::on_event(const UIEvent &event){
        switch(event.type()){
            case EventType::Swipe:
                if(const auto *swipe = event.get_if<watch_ui::event::Swipe>()){
                    if(swipe->direction == watch_ui::event::SwipeDirection::Left || swipe->direction == watch_ui::event::SwipeDirection::Right){
                        navigation::show(SCREEN_ID_SLEEP_GUARDS);
                        return true;
                    }
                }
                break;

            default:
                break;
        }

        return false;
    }

    void SleepScreen::sleep_enable_switch_cb(lv_event_t *event){
        auto *obj = lv_event_get_target_obj(event);
        services::sleep_diagnostics_service::set_enabled(lv_obj_has_state(obj, LV_STATE_CHECKED));
    }

    void SleepScreen::sleep_reset_button_cb(lv_event_t *event){
        services::sleep_diagnostics_service::reset();
        refresh();
    }
}