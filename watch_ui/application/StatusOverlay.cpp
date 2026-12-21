#include "StatusOverlay.h"
#include "Display.h"
#include "Navigation.h"
#include "esp_log.h"
#include "AXP2101.h"
#include "Bluetooth.h"
#include "GPSService.h"
#include "IconsBattery.h"
#include "IconsGPS.h"
#include "UiHelpers.h"
#include "screens.h"
#include "lvgl.h"
#include <cstdio>

namespace watch_ui::application::status_overlay{
    namespace{
        bool ready = false;
        lv_obj_t *status_overlay = nullptr;

        void back_clicked(lv_event_t *) {
            (void)navigation::back();
        }

        void set_battery_text(lv_obj_t *label, const auto &battery) {
            char text[8] = "--%";
            if(battery.percentage_valid) std::snprintf(text, sizeof(text), "%u%%", static_cast<unsigned>(battery.percentage));
            ui_helpers::set_text(label, text);
        }
        
        struct BatteryIcons {
            const char *normal;
            const char *charging;
        };

        // Indexed by battery level in 10% increments, with 95% treated as full.
        constexpr BatteryIcons battery_icons[] = {
            {ICON_BATTERY_0, ICON_CHARGING_0},
            {ICON_BATTERY_10, ICON_CHARGING_10},
            {ICON_BATTERY_20, ICON_CHARGING_20},
            {ICON_BATTERY_30, ICON_CHARGING_30},
            {ICON_BATTERY_40, ICON_CHARGING_40},
            {ICON_BATTERY_50, ICON_CHARGING_50},
            {ICON_BATTERY_60, ICON_CHARGING_60},
            {ICON_BATTERY_70, ICON_CHARGING_70},
            {ICON_BATTERY_80, ICON_CHARGING_80},
            {ICON_BATTERY_90, ICON_CHARGING_90},
            {ICON_BATTERY_100, ICON_CHARGING_100},
        };

        void set_battery_icon(lv_obj_t *icon, const auto &battery) {
            if (!icon) return;
            const int value = battery.percentage_valid ? battery.percentage : 0;
            const auto &icons = battery_icons[value >= 95 ? 10 : value / 10];
            ui_helpers::set_text(icon, battery.charging ? icons.charging : icons.normal);
        }

        void set_bluetooth_icon(lv_obj_t *obj) {
            if (!obj) return;

            const auto bt = hardware::bluetooth::get_status();
            const bool connected = bt.state == hardware::bluetooth::State::connected || bt.state == hardware::bluetooth::State::authenticated;
            const bool enabled = bt.state == hardware::bluetooth::State::starting || bt.state == hardware::bluetooth::State::idle || bt.state == hardware::bluetooth::State::advertising || connected;

            // Preserve the connected color chosen in EEZ before applying gray.
            static const auto connected_color = lv_obj_get_style_text_color(obj, LV_PART_MAIN);
            ui_helpers::set_hidden(obj, !enabled);
            if (!enabled) return;
            const auto color = connected ? connected_color : lv_color_hex(COLOR_DISABLED);
            ui_helpers::set_text_color(obj, color);
        }

        void set_gps_icon(lv_obj_t *obj) {
            if (!obj) return;

            using namespace services::gps_service;
            const auto gps = get_status();
            const bool enabled = gps.effective_mode != Mode::disabled || gps.powered;
            const bool fix = gps.position.state == PositionState::live;
            // In On-demand mode the receiver keeps running without UART output
            // while no view or acquisition needs data. This is not a search.
            const bool standby = gps.effective_mode == Mode::on_demand && gps.phase == Phase::waiting &&
                gps.powered && !gps.receiver_streaming && !gps.live_view_requested && !gps.position_requested &&
                (gps.receiver_state == ReceiverState::standby || gps.receiver_state == ReceiverState::starting);

            uint32_t color = COLOR_SEARCHING;
            const char *symbol = ICON_GPS_SEARCHING;
            if(!enabled){
                color = COLOR_DISABLED;
                symbol = ICON_GPS_OFF;
            }else if(fix){
                color = COLOR_FIXED;
                symbol = ICON_GPS_FIX;
            }else if(standby){
                color = 0xFFFFFF;
                symbol = ICON_GPS;
            }

            ui_helpers::set_text_color(obj, lv_color_hex(color));
            ui_helpers::set_text(obj, symbol);
        }
    }

    void init(){
        if (status_overlay || !objects.status_overlay) return;

        // The designer supplies the button on the overlay page. Give it its
        // own top-layer parentage so hiding the indicators never hides Back.
        // Reparent it first so the passive indicators remain above it.
        auto *back_button = objects.status_back_button;
        if (back_button && lv_obj_get_parent(back_button) == objects.status_overlay) {
            lv_obj_set_parent(back_button, lv_layer_top());
            ui_helpers::make_passive(back_button);
            lv_obj_add_flag(back_button, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(back_button, back_clicked, LV_EVENT_CLICKED, nullptr);
        } else {
            ESP_LOGE("StatusOverlay", "Expected status_back_button under status_overlay");
        }

        status_overlay = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(status_overlay);
        lv_obj_set_size(status_overlay, lv_pct(100), lv_pct(100));
        lv_obj_align(status_overlay, LV_ALIGN_TOP_MID, 0, 0);

        while(lv_obj_get_child_count(objects.status_overlay) > 0) {
            lv_obj_set_parent(lv_obj_get_child(objects.status_overlay, 0), status_overlay);
        }

        ui_helpers::make_passive(status_overlay);
        ready = true;
    }

    void refresh(){
        if(!ready || lv_obj_has_flag(status_overlay, LV_OBJ_FLAG_HIDDEN)) return;

        const auto status = display::get_status();
        if(!status.requested_awake || status.shutdown_held || (status.state != display::State::awake && status.state != display::State::waking)) return;
        
        const auto battery = hardware::axp2101::get_battery_state();

        set_battery_text(objects.status_battery_text, battery);
        set_battery_icon(objects.status_battery_icon, battery);
        set_bluetooth_icon(objects.status_bluetooth_icon);
        set_gps_icon(objects.status_gps_icon);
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
                refresh();
                break;
            default: break;
        }
    }

    void set_indicators_visible(bool visible){
        if(!status_overlay) return;

        if(visible){
            lv_obj_remove_flag(status_overlay, LV_OBJ_FLAG_HIDDEN);
            refresh();
        }else{
            lv_obj_add_flag(status_overlay, LV_OBJ_FLAG_HIDDEN);
        }
    }

    void set_back_visible(bool visible) {
        ui_helpers::set_hidden(objects.status_back_button, !visible);
    }
}
