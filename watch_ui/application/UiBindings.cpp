#include "UiBindings.h"
#include "AXP2101.h"
#include "TimeService.h"
#include "Bluetooth.h"
#include "screens.h"
#include "lvgl.h"
#include <cstdio>
#include <cstring>
#include <ctime>

namespace watch_ui::application::ui_bindings {
namespace {
    void set_text(lv_obj_t *obj, const char *text) {
        if (obj && std::strcmp(lv_label_get_text(obj), text) != 0) lv_label_set_text(obj, text);
    }

    void set_percentage(lv_obj_t *label, const BatteryInfo &battery) {
        char text[8] = "--%";
        if (battery.percentage_valid)
            std::snprintf(text, sizeof(text), "%u%%", static_cast<unsigned>(battery.percentage));
        set_text(label, text);
    }

    // The EU switches at 01:00 UTC on the last Sunday of March/October.
    // Derive that Sunday from UTC's day/weekday; never change process TZ or RTC.
    bool is_cest(const std::tm &utc) {
        if (utc.tm_mon < 2 || utc.tm_mon > 9) return false;
        if (utc.tm_mon > 2 && utc.tm_mon < 9) return true;
        const int last_sunday = 31 - (utc.tm_wday + 31 - utc.tm_mday) % 7;
        const bool at_or_after = utc.tm_mday > last_sunday ||
            (utc.tm_mday == last_sunday && utc.tm_hour >= 1);
        return utc.tm_mon == 2 ? at_or_after : !at_or_after;
    }
}

BatteryInfo read_battery_info() {
    const auto b = hardware::axp2101::get_battery_state();
    return {b.valid, b.percentage_valid && b.percentage <= 100, b.percentage, b.charging, b.charger_connected};
}

void refresh_clock() {
    uint32_t seconds = 0;
    if (services::time_service::read_utc(seconds) != ESP_OK) {
        set_text(objects.time_label_1, "--:--");
        return;
    }
    std::time_t time = static_cast<std::time_t>(seconds);
    std::tm utc{};
    if (!gmtime_r(&time, &utc)) { set_text(objects.time_label_1, "--:--"); return; }
    // No date is displayed, so only adjust the hour and retain UTC minutes.
    const unsigned hour = (utc.tm_hour + (is_cest(utc) ? 2 : 1)) % 24;
    char text[8]{};
    std::snprintf(text, sizeof(text), "%02u:%02u", hour, static_cast<unsigned>(utc.tm_min) % 60);
    set_text(objects.time_label_1, text);
}

void refresh_charging_screen() {
    const auto b = read_battery_info();
    set_percentage(objects.charge_percent_label, b);
    const int value = b.percentage_valid ? b.percentage : 0;
    if (objects.charge_prcentage_arc && lv_arc_get_value(objects.charge_prcentage_arc) != value)
        lv_arc_set_value(objects.charge_prcentage_arc, value);
}

void clear_pairing_screen() { set_text(objects.obj0, "------"); }
void refresh_pairing_screen() {
    // Exact label name from the current EEZ export. Never log the PIN.
    const auto status = hardware::bluetooth::get_status();
    if (status.state != hardware::bluetooth::State::connected || status.authenticated ||
        status.active_pairing_pin < 100000 || status.active_pairing_pin > 999999) {
        clear_pairing_screen();
        return;
    }
    char text[8]{};
    std::snprintf(text, sizeof(text), "%06u", static_cast<unsigned>(status.active_pairing_pin));
    set_text(objects.obj0, text);
}
}
