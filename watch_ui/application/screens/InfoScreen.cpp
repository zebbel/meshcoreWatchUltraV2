#include "InfoScreen.h"
#include "UiBindings.h"

namespace watch_ui::application {
namespace {
    constexpr TimerId clock_timer = 1;
}

void InfoScreen::init() {
    subscribe(EventType::Overflow);
    // The Info screen owns its live clock and status refreshes while visible.
    subscribe(EventType::BatteryStatusChanged);
    subscribe(EventType::BluetoothLinkChanged);
    subscribe(EventType::MeshCoreStateChanged);
    start_timer(clock_timer, 1000, true, TimerMode::ScreenVisible);
}

void InfoScreen::on_enter() { ui_bindings::refresh_info_screen(); }
void InfoScreen::on_wake() { ui_bindings::refresh_info_screen(); }

bool InfoScreen::on_event(const UIEvent &event) {
    switch (event.type()) {
        case EventType::Overflow:
        case EventType::BatteryStatusChanged:
        case EventType::BluetoothLinkChanged:
        case EventType::MeshCoreStateChanged:
            ui_bindings::refresh_info_screen();
            return true;
        default: return false;
    }
}

void InfoScreen::on_timer(TimerId id) { if (id == clock_timer) ui_bindings::refresh_clock(); }
}
