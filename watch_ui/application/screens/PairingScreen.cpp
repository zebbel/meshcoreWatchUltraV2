#include "PairingScreen.h"

#include "UiBindings.h"
#include "UIEvents.h"

namespace watch_ui::application {
void PairingScreen::init() {
    ui_bindings::clear_pairing_screen(); // remove the designer placeholder PIN
    subscribe(EventType::Overflow);
    subscribe(EventType::BluetoothLinkChanged);
}

void PairingScreen::on_enter() {
    refresh();
}

void PairingScreen::on_wake() {
    refresh();
}

void PairingScreen::on_exit() { ui_bindings::clear_pairing_screen(); }
void PairingScreen::on_sleep() { ui_bindings::clear_pairing_screen(); }

bool PairingScreen::on_event(const UIEvent &event) {
    if (event.type() == EventType::Overflow || event.type() == EventType::BluetoothLinkChanged) {
        refresh();
        return true;
    }
    return false;
}

void PairingScreen::refresh() const {
    ui_bindings::refresh_pairing_screen();
}
}
