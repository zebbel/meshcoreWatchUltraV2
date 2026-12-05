#include "ChargingScreen.h"

#include "UiBindings.h"
#include "UIEvents.h"
#include "Display.h"
#include "WatchSettings.h"

namespace watch_ui::application {
void ChargingScreen::init() {
    subscribe(EventType::Overflow);
    subscribe(EventType::BatteryStatusChanged);
}

void ChargingScreen::on_enter() {
    display::set_brightness(20);
    refresh();
}

void ChargingScreen::on_exit(){
    display::set_brightness(get_settings().brightness_percent);
}

void ChargingScreen::on_wake() {
    refresh();
}

bool ChargingScreen::on_event(const UIEvent &event) {
    if (event.type() == EventType::Overflow || event.type() == EventType::BatteryStatusChanged) {
        refresh();
        return true;
    }
    return false;
}

void ChargingScreen::refresh() const {
    ui_bindings::refresh_charging_screen();
}
}
