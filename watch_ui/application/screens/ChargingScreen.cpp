#include "ChargingScreen.h"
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
            ui_helpers::set_percentage(objects.charge_percent_label, battery.percentage, battery.percentage_valid);
            const int value = battery.percentage_valid ? battery.percentage : 0;
            if (objects.charge_prcentage_arc && lv_arc_get_value(objects.charge_prcentage_arc) != value) lv_arc_set_value(objects.charge_prcentage_arc, value);
        }
    }

    void ChargingScreen::init(){
        subscribe(EventType::Overflow);
        subscribe(EventType::BatteryStatusChanged);
    }

    void ChargingScreen::on_enter(){
        (void)display::set_brightness(get_settings().charging_brightness_percent);
        status_overlay::set_visible(false);
        refresh_charging_screen();
    }

    void ChargingScreen::on_exit(){
        (void)display::set_brightness(get_settings().brightness_percent);
        status_overlay::set_visible(true);
    }

    void ChargingScreen::on_wake(){
        refresh_charging_screen();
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
