#include "MainScreen.h"

#include "UiBindings.h"
#include "UIEvents.h"

namespace watch_ui::application {
void MainScreen::init() {
    subscribe(EventType::Overflow);
    subscribe(EventType::BatteryStatusChanged);
    subscribe(EventType::BluetoothLinkChanged);
    subscribe(EventType::MeshCoreStateChanged);
}

void MainScreen::on_enter() {
    refresh();
}

void MainScreen::on_wake() {
    refresh();
}

bool MainScreen::on_event(const UIEvent &event) {
    if (event.type() == EventType::Overflow || event.type() == EventType::BatteryStatusChanged ||
        event.type() == EventType::BluetoothLinkChanged || event.type() == EventType::MeshCoreStateChanged) {
        refresh();
        return true;
    }
    return false;
}

void MainScreen::refresh() const {
    ui_bindings::refresh_main_screen();
}
}
