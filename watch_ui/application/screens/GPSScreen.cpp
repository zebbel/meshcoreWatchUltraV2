#include "GPSScreen.h"
#include "Navigation.h"
#include "GPSService.h"
#include "UiHelpers.h"
#include "screens.h"

namespace watch_ui::application {
    namespace {
        void refresh(){
            const auto gps = services::gps_service::get_status();

            ui_helpers::set_text(objects.gps_visible_value, gps.satellites_visible);
            ui_helpers::set_text(objects.gps_received_value, gps.satellites_received);
            ui_helpers::set_text(objects.gps_tracked_value, gps.satellites_tracked);
            ui_helpers::set_text(objects.gps_used_value, gps.satellites_used);
            ui_helpers::set_minutes_seconds(objects.gps_elapsed_value, gps.acquisition_elapsed_seconds);
            ui_helpers::set_text(objects.gps_lead_value, gps.wake_lead_ms, " ms");

            switch(gps.effective_mode){
                case services::gps_service::Mode::disabled:
                    ui_helpers::set_text(objects.gps_mode_label, "Off");
                    break;
                case services::gps_service::Mode::continuous:
                    ui_helpers::set_text(objects.gps_mode_label, "Continuous");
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
    }

    void GPSScreen::on_enter(){
        services::gps_service::set_live_view(true);
        refresh();
    }

    void GPSScreen::on_wake(){
        services::gps_service::set_live_view(true);
        refresh();
    }

    void GPSScreen::on_sleep(){
        services::gps_service::set_live_view(false);
    }

    void GPSScreen::on_exit(){
        services::gps_service::set_live_view(false);
    }

    esp_err_t GPSScreen::on_back() {
        return navigation::show(SCREEN_ID_MAIN);
    }

    bool GPSScreen::on_event(const UIEvent &event){
        switch(event.type()){
            case EventType::GpsStatusChanged:
            case EventType::Overflow:
                refresh();
                return true;

            default:
                return false;
        }
    }
}