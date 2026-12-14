#include "PairingScreen.h"
#include "Bluetooth.h"
#include "screens.h"
#include <cstdio>
#include <cstring>

namespace watch_ui::application {
    namespace{
        void set_text(lv_obj_t *obj, const char *text){
            if (obj && std::strcmp(lv_label_get_text(obj), text) != 0) lv_label_set_text(obj, text);
        }

        void clear_pairing_screen(){
            set_text(objects.obj0, "------"); 
        }

        void refresh_pairing_screen(){
            // Exact label name from the current EEZ export. Never log the PIN.
            const auto status = hardware::bluetooth::get_status();
            if(status.state != hardware::bluetooth::State::connected || status.authenticated || status.active_pairing_pin < 100000 || status.active_pairing_pin > 999999) {
                clear_pairing_screen();
                return;
            }
            char text[8]{};
            std::snprintf(text, sizeof(text), "%06u", static_cast<unsigned>(status.active_pairing_pin));
            set_text(objects.obj0, text);
        }
    }

    void PairingScreen::init() {
        clear_pairing_screen(); // remove the designer placeholder PIN
        subscribe(EventType::Overflow);
        subscribe(EventType::BluetoothLinkChanged);
    }

    void PairingScreen::on_enter(){
        refresh_pairing_screen();
    }
    void PairingScreen::on_wake(){
        refresh_pairing_screen();
    }
    void PairingScreen::on_exit(){
        clear_pairing_screen();
    }
    void PairingScreen::on_sleep(){
        clear_pairing_screen();
    }

    bool PairingScreen::on_event(const UIEvent &event) {
        switch (event.type()) {
            case EventType::Overflow:
            case EventType::BluetoothLinkChanged:
                refresh_pairing_screen();
                return true;
            default: return false;
        }
    }
}
