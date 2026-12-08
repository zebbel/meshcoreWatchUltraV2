#include "PairingScreen.h"
#include "UiBindings.h"

namespace watch_ui::application {
void PairingScreen::init() {
    ui_bindings::clear_pairing_screen(); // remove the designer placeholder PIN
    subscribe(EventType::Overflow);
    subscribe(EventType::BluetoothLinkChanged);
}

void PairingScreen::on_enter() { ui_bindings::refresh_pairing_screen(); }
void PairingScreen::on_wake() { ui_bindings::refresh_pairing_screen(); }
void PairingScreen::on_exit() { ui_bindings::clear_pairing_screen(); }
void PairingScreen::on_sleep() { ui_bindings::clear_pairing_screen(); }

bool PairingScreen::on_event(const UIEvent &event) {
    switch (event.type()) {
        case EventType::Overflow:
        case EventType::BluetoothLinkChanged:
            ui_bindings::refresh_pairing_screen();
            return true;
        default: return false;
    }
}
}
