#include "ChargingScreen.h"
#include "UiBindings.h"
#include "Display.h"
#include "WatchSettings.h"
#include "StatusOverlay.h"

namespace watch_ui::application {

void ChargingScreen::init() {
    subscribe(EventType::Overflow);
    subscribe(EventType::BatteryStatusChanged);
}

void ChargingScreen::on_enter() {
    (void)display::set_brightness(get_settings().charging_brightness_percent);
    status_overlay::set_visible(false);
    ui_bindings::refresh_charging_screen();
}

void ChargingScreen::on_exit(){
    (void)display::set_brightness(get_settings().brightness_percent);
    status_overlay::set_visible(true);
}

void ChargingScreen::on_wake() { ui_bindings::refresh_charging_screen(); }

bool ChargingScreen::on_event(const UIEvent &event) {
    switch (event.type()) {
        case EventType::Overflow:
        case EventType::BatteryStatusChanged:
            ui_bindings::refresh_charging_screen();
            return true;
        default: return false;
    }
}
}
