#include "SleepGuardScreen.h"
#include "UiHelpers.h"
#include "SleepDiagnosticsService.h"
#include "Navigation.h"
#include "screens.h"

namespace watch_ui::application {
    namespace {
        void refresh(){
            const auto sleep_status = services::sleep_diagnostics_service::get_status();

            const auto &gps = sleep_status.application_locks.locks[static_cast<size_t>(power_lock_diagnostics::Id::gps_uart)];
            const uint32_t gps_pct = sleep_status.measured_us ? 100ULL * gps.held_us / sleep_status.measured_us : 0;
            ui_helpers::set_text(objects.sleep_guard_gps_percentage, gps_pct, "%");
            ui_helpers::set_bar(objects.sleep_guard_gps_bar, gps_pct);
            ui_helpers::set_seconds(objects.sleep_guard_gps_value, gps.held_us);

            const auto &sd = sleep_status.application_locks.locks[static_cast<size_t>(power_lock_diagnostics::Id::sd_active)];
            const uint32_t sd_pct = sleep_status.measured_us ? 100ULL * sd.held_us / sleep_status.measured_us : 0;
            ui_helpers::set_text(objects.sleep_guard_sd_percentage, sd_pct, "%");
            ui_helpers::set_bar(objects.sleep_guard_sd_bar, sd_pct);
            ui_helpers::set_seconds(objects.sleep_guard_sd_value, sd.held_us);
        }
    }

    void SleepGuardScreen::init() {
        subscribe(EventType::Swipe);
    }

    void SleepGuardScreen::on_enter(){
        refresh();
    }

    void SleepGuardScreen::on_wake(){
        refresh();
    }

    esp_err_t SleepGuardScreen::on_back() {
        return navigation::show(SCREEN_ID_SLEEP);
    }

    bool SleepGuardScreen::on_event(const UIEvent &event){
        switch(event.type()){
            case EventType::Swipe:
                if(const auto *swipe = event.get_if<watch_ui::event::Swipe>()){
                    if(swipe->direction == watch_ui::event::SwipeDirection::Left || swipe->direction == watch_ui::event::SwipeDirection::Right){
                        navigation::show(SCREEN_ID_SLEEP);
                        return true;
                    }
                }
                break;

            default:
                break;
        }

        return false;
    }
}