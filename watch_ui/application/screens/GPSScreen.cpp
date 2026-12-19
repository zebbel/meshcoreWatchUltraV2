#include "GPSScreen.h"
#include "GPSService.h"
#include "UiHelpers.h"
#include "screens.h"

namespace watch_ui::application {
    namespace {
        void refresh_satelites(){
            const auto gps = services::gps_service::get_status();

            ui_helpers::set_text(objects.gps_visible_value, gps.satellites_visible);
            ui_helpers::set_text(objects.gps_received_value, gps.satellites_received);
            ui_helpers::set_text(objects.gps_tracked_value, gps.satellites_tracked);
            ui_helpers::set_text(objects.gps_used_value, gps.satellites_used);

            char text[20];
            std::snprintf(text, sizeof(text), "%02u:%02u", static_cast<unsigned>(gps.acquisition_elapsed_seconds / 60), static_cast<unsigned>(gps.acquisition_elapsed_seconds % 60));
            ui_helpers::set_text(objects.gps_elapsed_value, text);
            ui_helpers::set_text(objects.gps_lead_value, gps.wake_lead_ms, " ms");

            switch(gps.effective_mode){
                case services::gps_service::Mode::disabled:
                    ui_helpers::set_text(objects.gps_mode_label, "Off");
                    break;
                case services::gps_service::Mode::continuous:
                    ui_helpers::set_text(objects.gps_mode_label, "Continuos");
                    break;
                case services::gps_service::Mode::periodic:
                    ui_helpers::set_text(objects.gps_mode_label, "Periodic");
                    break;
                case services::gps_service::Mode::on_demand:
                    ui_helpers::set_text(objects.gps_mode_label, "on demand");
                    break;
                default:
                    break;
            }

            switch(gps.phase){
                case services::gps_service::Phase::disabled:    ui_helpers::set_text(objects.gps_phase_label, "Off"); break;
                case services::gps_service::Phase::waiting:     ui_helpers::set_text(objects.gps_phase_label, "Waiting"); break;
                case services::gps_service::Phase::acquiring:   ui_helpers::set_text(objects.gps_phase_label, "Acquiring"); break;
                case services::gps_service::Phase::tracking:    ui_helpers::set_text(objects.gps_phase_label, "Tracking"); break;
                case services::gps_service::Phase::releasing:   ui_helpers::set_text(objects.gps_phase_label, "Stopping"); break;
            }
        }
    }

    void GPSScreen::init() {
        subscribe(EventType::GpsStatusChanged);
        subscribe(EventType::Overflow);

        lv_obj_add_event_cb(objects.gps_switch, gps_switch_cb, LV_EVENT_VALUE_CHANGED, this);
    }

    void GPSScreen::on_enter(){
        services::gps_service::set_live_view(true);
        const auto gps = services::gps_service::get_status();

        if(gps.continuous_requested){
            lv_obj_add_state(objects.gps_switch, LV_STATE_CHECKED);
        }else{
            lv_obj_remove_state(objects.gps_switch, LV_STATE_CHECKED);
        }
        
        refresh_satelites();
    }

    void GPSScreen::on_wake(){
        services::gps_service::set_live_view(true);
        refresh_satelites();
    }

    void GPSScreen::on_sleep() {
        services::gps_service::set_live_view(false);
    }

    bool GPSScreen::on_event(const UIEvent &event){
        switch(event.type()){
            case EventType::GpsStatusChanged:
            case EventType::Overflow:
                refresh_satelites();
                return true;

            default:
                return false;
        }
    }

    void GPSScreen::gps_switch_cb(lv_event_t *event){
        auto *obj = lv_event_get_target_obj(event);

        if(lv_obj_has_state(obj, LV_STATE_CHECKED)){
            services::gps_service::start_continuous();
        }else{
            services::gps_service::stop_continuous();
        }
    }
}