#include "InfoScreen.h"

#include "UiBindings.h"
#include "UIEvents.h"

namespace watch_ui::application {
namespace {
    constexpr TimerId kClockTimer = 1;
}

void InfoScreen::init() {
    subscribe(EventType::Overflow);
    // The Info screen owns its live clock and status refreshes while visible.
    subscribe(EventType::BatteryStatusChanged);
    subscribe(EventType::BluetoothLinkChanged);
    subscribe(EventType::MeshCoreStateChanged);
    start_timer(kClockTimer, 1000, true, TimerMode::ScreenVisible);
}

void InfoScreen::on_enter() {
    refresh();
}

void InfoScreen::on_wake() {
    refresh();
}

bool InfoScreen::on_event(const UIEvent &event) {
    if (event.type() == EventType::Overflow || event.type() == EventType::BatteryStatusChanged ||
        event.type() == EventType::BluetoothLinkChanged || event.type() == EventType::MeshCoreStateChanged) {
        refresh();
        return true;
    }
    return false;
}

void InfoScreen::on_timer(TimerId id) {
    if (id == kClockTimer) ui_bindings::refresh_clock();
}

void InfoScreen::refresh() const {
    ui_bindings::refresh_info_screen();
}
}
