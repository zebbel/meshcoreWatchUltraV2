#include "ChargingScreen.h"
#include "Navigation.h"
#include "Application.h"
#include "AXP2101.h"
#include "screens.h"
#include "Display.h"
#include "WatchSettings.h"
#include "StatusOverlay.h"
#include "UiHelpers.h"

namespace watch_ui::application{
    namespace{
        void refresh_charging_screen() {
            const auto battery = hardware::axp2101::get_battery_state();
            ui_helpers::set_text(objects.charge_percent_label, battery.percentage, "%");
            const int value = battery.percentage_valid ? battery.percentage : 0;
            ui_helpers::set_arc_value(objects.charge_prcentage_arc, value);
        }
    }

    void ChargingScreen::init(){
        subscribe(EventType::Overflow);
        subscribe(EventType::BatteryStatusChanged);
    }

    void ChargingScreen::on_enter(){
        controller::set_keep_awake(true);
        (void)display::set_brightness(get_settings().charging_brightness_percent);

        status_overlay::set_indicators_visible(false);
        status_overlay::set_back_visible(false);

        refresh_charging_screen();
    }

    void ChargingScreen::on_exit(){
        controller::set_keep_awake(false);
        (void)display::set_brightness(get_settings().brightness_percent);

        status_overlay::set_indicators_visible(true);
        status_overlay::set_back_visible(true);
    }

    void ChargingScreen::on_wake(){
        controller::set_keep_awake(true);
        refresh_charging_screen();
    }

    esp_err_t ChargingScreen::on_back() {
        return navigation::show(SCREEN_ID_INFO);
    }

    bool ChargingScreen::on_event(const UIEvent &event){
        switch (event.type()) {
            case EventType::Overflow:
            case EventType::BatteryStatusChanged:
                refresh_charging_screen();
                return true;
            default: return false;
        }
    }
}
