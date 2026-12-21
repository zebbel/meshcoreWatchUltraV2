#include "InfoScreen.h"
#include "LocalTime.h"
#include "DailySteps.h"
#include "StatusOverlay.h"
#include "UiHelpers.h"
#include "screens.h"
#include <cstdio>
#include <ctime>

namespace watch_ui::application {
    namespace {
        constexpr TimerId clock_timer = 1;

        void refresh_clock(){
            std::tm local{};
            if(!local_time::read(local)){
                ui_helpers::set_text(objects.info_time_label, "--:--");
                return;
            }
            char text[8]{};
            std::snprintf(text, sizeof(text), "%02u:%02u", static_cast<unsigned>(local.tm_hour), static_cast<unsigned>(local.tm_min));
            ui_helpers::set_text(objects.info_time_label, text);
        }

        void refresh_steps(){
            ui_helpers::set_text(objects.info_steps, daily_steps::get_steps());
        }

        void refresh(){
            refresh_clock();
            refresh_steps();
        }
    }

    void InfoScreen::init() {
        subscribe(EventType::Overflow);
        // Only the clock belongs to Info; the shared status bar is global.
        subscribe(EventType::MeshCoreStateChanged);
        subscribe(EventType::MotionStatusChanged);
        start_timer(clock_timer, 1000, true, TimerMode::ScreenVisible);
    }

    void InfoScreen::on_enter(){
        status_overlay::set_back_visible(false);
        refresh();
    }

    void InfoScreen::on_exit(){
        status_overlay::set_back_visible(true);
    }

    void InfoScreen::on_wake(){
        refresh();
    }

    esp_err_t InfoScreen::on_back() {
        // Info is the root page.
        return ESP_ERR_NOT_SUPPORTED;
    }

    bool InfoScreen::on_event(const UIEvent &event) {
        switch (event.type()) {
            case EventType::Overflow:
                refresh();
                return true;
            case EventType::MeshCoreStateChanged:
                refresh_clock();
                return true;
            case EventType::MotionStatusChanged:
                refresh_steps();
                return true;
            default: return false;
        }
    }

    void InfoScreen::on_timer(TimerId id){
        if (id == clock_timer) refresh();
    }
}
