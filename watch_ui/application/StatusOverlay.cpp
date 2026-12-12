#include "StatusOverlay.h"
#include "Display.h"
#include "UiBindings.h"
#include "AXP2101.h"
#include "Bluetooth.h"
#include "GPSService.h"
#include "IconsBattery.h"
#include "IconsGPS.h"
#include "screens.h"
#include "lvgl.h"
#include "esp_log.h"
#include <cstdio>
#include <cstring>

namespace watch_ui::application::status_overlay{
    namespace{
        constexpr char tag[] = "StatusOverlay";
        bool ready = false;
        lv_obj_t *status_overlay = nullptr;

        // The top-layer widget is decorative; let touches reach the active page.
        void make_passive(lv_obj_t *obj){
            lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICK_FOCUSABLE);
            lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
            const auto count = lv_obj_get_child_count(obj);
            for(uint32_t i = 0; i < count; ++i){
                make_passive(lv_obj_get_child(obj, static_cast<int32_t>(i)));
            }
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

        void set_text(lv_obj_t *obj, const char *text) {
            if (obj && std::strcmp(lv_label_get_text(obj), text) != 0) lv_label_set_text(obj, text);
        }

        void set_percentage(lv_obj_t *label, const auto &battery) {
            char text[8] = "--%";
            if (battery.percentage_valid)
                std::snprintf(text, sizeof(text), "%u%%", static_cast<unsigned>(battery.percentage));
            set_text(label, text);
        }

        void set_hidden(lv_obj_t *obj, bool hidden) {
            if (!obj || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return;
            if (hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
        }
        
        void set_battery(lv_obj_t *icon, const auto &battery) {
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

        void set_bluetooth_icon(lv_obj_t *obj, const BluetoothInfo &bt) {
            if (!obj) return;
            // Preserve the connected color chosen in EEZ before applying gray.
            static const auto connected_color = lv_obj_get_style_text_color(obj, LV_PART_MAIN);
            set_hidden(obj, !bt.enabled);
            if (!bt.enabled) return;
            const auto color = bt.connected ? connected_color : lv_color_hex(COLOR_DISABLED);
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
        }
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

    void init(){
        if (status_overlay || !objects.status_overlay) return;

        status_overlay = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(status_overlay);
        lv_obj_set_size(status_overlay, lv_pct(100), lv_pct(100));
        lv_obj_align(status_overlay, LV_ALIGN_TOP_MID, 0, 0);

        while(lv_obj_get_child_count(objects.status_overlay) > 0) {
            lv_obj_set_parent(lv_obj_get_child(objects.status_overlay, 0), status_overlay);
        }

        make_passive(status_overlay);
        ready = true;
    }

    void refresh(){
        if(!ready) return;
        const auto status = display::get_status();
        if(!status.requested_awake || status.shutdown_held || (status.state != display::State::awake && status.state != display::State::waking)) return;
        
        const auto battery = hardware::axp2101::get_battery_state();

        set_percentage(objects.status_battery_text, battery);
        set_battery(objects.status_battery_icon, battery);
        set_bluetooth_icon(objects.status_bluetooth_icon, read_bluetooth_info());
        set_gps_icon(objects.status_gps_icon, read_gps_info());
    }

    void on_event(const UIEvent &event){
        // These are already subscribed globally by DisplayPolicy. Read current
        // snapshots rather than assuming a hint contains the latest values.
        switch(event.type()){
            case EventType::BatteryStatusChanged:
            case EventType::ChargerConnected:
            case EventType::ChargerDisconnected:
            case EventType::BluetoothLinkChanged:
            case EventType::MeshCoreStateChanged:
            case EventType::Overflow:
            case EventType::GpsStatusChanged:
            case EventType::GpsFixAcquired:
            case EventType::GpsFixLost:
                refresh();
                break;
            default: break;
        }
    }

    void set_visible(bool visible){
        if(!status_overlay) return;

        if(visible){
            lv_obj_remove_flag(status_overlay, LV_OBJ_FLAG_HIDDEN);
            refresh();
        }else{
            lv_obj_add_flag(status_overlay, LV_OBJ_FLAG_HIDDEN);
        }
    }
}
