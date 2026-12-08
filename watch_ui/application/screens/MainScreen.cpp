#include "MainScreen.h"
#include "UiBindings.h"

namespace watch_ui::application {
void MainScreen::init() {
    subscribe(EventType::Overflow);
    subscribe(EventType::BatteryStatusChanged);
    subscribe(EventType::BluetoothLinkChanged);
    subscribe(EventType::MeshCoreStateChanged);
}

void MainScreen::on_enter() { ui_bindings::refresh_main_screen(); }
void MainScreen::on_wake() { ui_bindings::refresh_main_screen(); }

bool MainScreen::on_event(const UIEvent &event) {
    switch (event.type()) {
        case EventType::Overflow:
        case EventType::BatteryStatusChanged:
        case EventType::BluetoothLinkChanged:
        case EventType::MeshCoreStateChanged:
            ui_bindings::refresh_main_screen();
            return true;
        default: return false;
    }
}
}
