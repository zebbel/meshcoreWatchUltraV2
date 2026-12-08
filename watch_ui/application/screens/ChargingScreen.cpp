#include "ChargingScreen.h"
#include "UiBindings.h"
#include "Display.h"
#include "WatchSettings.h"

namespace watch_ui::application {
namespace {
    constexpr uint8_t charging_brightness_percent = 20;
}

void ChargingScreen::init() {
    subscribe(EventType::Overflow);
    subscribe(EventType::BatteryStatusChanged);
}

void ChargingScreen::on_enter() {
    (void)display::set_brightness(charging_brightness_percent);
    ui_bindings::refresh_charging_screen();
}

void ChargingScreen::on_exit() { (void)display::set_brightness(get_settings().brightness_percent); }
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
