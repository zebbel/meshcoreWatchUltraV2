#include "UiBindings.h"
#include "AXP2101.h"
#include "Bluetooth.h"
#include "GPSService.h"
#include "TimeService.h"
#include "screens.h"
#include "lvgl.h"
#include <cstdio>
#include <cstring>
#include <ctime>
#include "IconsBattery.h"
#include "IconsGPS.h"

#define COLOR_DISABLED 0x808080
#define COLOR_SEARCHING 0xFFB74D
#define COLOR_FIXED 0x4ADE80

namespace watch_ui::application::ui_bindings {
namespace {
    constexpr uint32_t bluetooth_gray = 0x8A8F98;

    void set_hidden(lv_obj_t *obj, bool hidden) {
        if (!obj || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return;
        if (hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
    void set_text(lv_obj_t *obj, const char *text) {
        if (obj && std::strcmp(lv_label_get_text(obj), text) != 0) lv_label_set_text(obj, text);
    }
    void set_bluetooth_icon(lv_obj_t *obj, const BluetoothInfo &bt) {
        if (!obj) return;
        // Preserve the connected color chosen in EEZ before applying gray.
        static const auto connected_color = lv_obj_get_style_text_color(obj, LV_PART_MAIN);
        set_hidden(obj, !bt.enabled);
        if (!bt.enabled) return;
        const auto color = bt.connected ? connected_color : lv_color_hex(bluetooth_gray);
        if (!lv_color_eq(lv_obj_get_style_text_color(obj, LV_PART_MAIN), color))
            lv_obj_set_style_text_color(obj, color, LV_PART_MAIN);
    }

    void set_gps_icon(lv_obj_t *obj, const GpsInfo &gps) {
        if (!obj) return;

        if(!gps.enabled){
            lv_obj_set_style_text_color(obj, lv_color_hex(COLOR_DISABLED), LV_PART_MAIN);
            set_text(obj, ICON_GPS_OFF);
        }else if(gps.enabled && !gps.fix){
            lv_obj_set_style_text_color(obj, lv_color_hex(COLOR_SEARCHING), LV_PART_MAIN);
            set_text(obj, ICON_GPS_SEARCHING);
        }else if(gps.enabled && gps.fix){
            lv_obj_set_style_text_color(obj, lv_color_hex(COLOR_FIXED), LV_PART_MAIN);
            set_text(obj, ICON_GPS_FIX);
        }

        /*
        static const auto fix_color = lv_obj_get_style_text_color(obj, LV_PART_MAIN);

        set_hidden(obj, !gps.enabled);
        if (!gps.enabled) return;

        const auto color = gps.fix ? fix_color : lv_color_hex(0x8A8F98);

        if (!lv_color_eq(lv_obj_get_style_text_color(obj, LV_PART_MAIN), color)) lv_obj_set_style_text_color(obj, color, LV_PART_MAIN);
        */
    }

    void set_percentage(lv_obj_t *label, const BatteryInfo &battery) {
        char text[8] = "--%";
        if (battery.percentage_valid)
            std::snprintf(text, sizeof(text), "%u%%", static_cast<unsigned>(battery.percentage));
        set_text(label, text);
    }
    
    void set_battery(lv_obj_t *icon, const BatteryInfo &battery) {
        if (!icon) return;
        const int value = battery.percentage_valid ? battery.percentage : 0;

        if(value >= 95) battery.charging ? set_text(icon, ICON_CHARGING_100) : set_text(icon, ICON_BATTERY_100);
        else if(value >= 90) battery.charging ? set_text(icon, ICON_CHARGING_90) : set_text(icon, ICON_BATTERY_90);
        else if(value >= 80) battery.charging ? set_text(icon, ICON_CHARGING_80) : set_text(icon, ICON_BATTERY_80);
        else if(value >= 70) battery.charging ? set_text(icon, ICON_CHARGING_70) : set_text(icon, ICON_BATTERY_70);
        else if(value >= 60) battery.charging ? set_text(icon, ICON_CHARGING_60) : set_text(icon, ICON_BATTERY_60);
        else if(value >= 50) battery.charging ? set_text(icon, ICON_CHARGING_50) : set_text(icon, ICON_BATTERY_50);
        else if(value >= 40) battery.charging ? set_text(icon, ICON_CHARGING_40) : set_text(icon, ICON_BATTERY_40);
        else if(value >= 30) battery.charging ? set_text(icon, ICON_CHARGING_30) : set_text(icon, ICON_BATTERY_30);
        else if(value >= 20) battery.charging ? set_text(icon, ICON_CHARGING_20) : set_text(icon, ICON_BATTERY_20);
        else if(value >= 10) battery.charging ? set_text(icon, ICON_CHARGING_10) : set_text(icon, ICON_BATTERY_20);
        else battery.charging ? set_text(icon, ICON_CHARGING_0) : set_text(icon, ICON_BATTERY_0);

        //if (lv_bar_get_value(bar) != value) lv_bar_set_value(bar, value, LV_ANIM_OFF);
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
    return {b.valid, b.percentage_valid && b.percentage <= 100,
            b.percentage, b.charging, b.charger_connected};
}
BluetoothInfo read_bluetooth_info() {
    const auto status = hardware::bluetooth::get_status();
    using hardware::bluetooth::State;
    const bool connected = status.state == State::connected || status.state == State::authenticated;
    const bool enabled = status.state == State::starting || status.state == State::idle ||
        status.state == State::advertising || connected;
    return {enabled, connected, connected && status.authenticated,
            connected && !status.authenticated && status.active_pairing_pin != 0};
}
GpsInfo read_gps_info() {
    using namespace services::gps_service;
    const auto status = get_status();

    return {
        status.effective_mode != Mode::disabled || status.powered,
        status.powered,
        status.position.state == PositionState::live,
        status.satellites_used
    };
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

void refresh_status_overlay() {
    const auto battery = read_battery_info();

    set_percentage(objects.status_battery_text, battery);
    set_battery(objects.status_battery_icon, battery);
    set_bluetooth_icon(objects.status_bluetooth_icon, read_bluetooth_info());
    set_gps_icon(objects.status_gps_icon, read_gps_info());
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
