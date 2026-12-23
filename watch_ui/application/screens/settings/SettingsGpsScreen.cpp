#include "SettingsGpsScreen.h"
#include "UiHelpers.h"
#include "Navigation.h"
#include "screens.h"
#include <array>
#include <algorithm>

namespace watch_ui::application {
    namespace {
        constexpr std::array<uint32_t, 12> gps_intervals = {
            30,       // 30 seconds
            60,       // 1 minute
            120,      // 2 minutes
            300,      // 5 minutes
            600,      // 10 minutes
            900,      // 15 minutes
            1800,     // 30 minutes
            3600,     // 1 hour
            7200,     // 2 hours
            21600,    // 6 hours
            43200,    // 12 hours
            86400     // 24 hours
        };

        void refresh(){
            meshcore::NodeSettings meshcore_settings{};
            meshcore::get_settings(meshcore_settings);

            ui_helpers::set_switch(objects.settings_gps_mode_off, !meshcore_settings.gps_enabled);
            ui_helpers::set_switch(objects.settings_gps_mode_demand, meshcore_settings.gps_enabled && meshcore_settings.gps_on_demand);
            ui_helpers::set_switch(objects.settings_gps_mode_periodic, meshcore_settings.gps_enabled && !meshcore_settings.gps_on_demand && meshcore_settings.gps_interval_seconds > 0);
            ui_helpers::set_switch(objects.settings_gps_mode_continuos, meshcore_settings.gps_enabled && !meshcore_settings.gps_on_demand && meshcore_settings.gps_interval_seconds == 0);

            ui_helpers::set_text(objects.settings_gps_interval_value, meshcore_settings.gps_interval_seconds, "s");
            ui_helpers::set_text(objects.settings_gps_timeout_value, meshcore_settings.gps_timeout_seconds, "s");
        }
    }

    void SettingsGpsScreen::init(){
        lv_obj_add_event_cb(objects.settings_gps_mode_off, mode_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_gps_mode_demand, mode_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_gps_mode_periodic, mode_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_gps_mode_continuos, mode_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_gps_interval_minus, interval_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_gps_interval_plus, interval_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_gps_timeout_minus, timeout_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(objects.settings_gps_timeout_plus, timeout_cb, LV_EVENT_CLICKED, nullptr );
    }

    void SettingsGpsScreen::on_enter(){
        refresh();
    }

    esp_err_t SettingsGpsScreen::on_back() {
        return navigation::show(SCREEN_ID_SETTINGS);
    }

    void SettingsGpsScreen::mode_cb(lv_event_t *event){
        auto *button = static_cast<lv_obj_t *>(lv_event_get_current_target(event));

        meshcore::NodeSettings meshcore_settings{};
        meshcore::get_settings(meshcore_settings);

        if(button == objects.settings_gps_mode_off){
            meshcore_settings.gps_enabled = false;
        }else if(button == objects.settings_gps_mode_demand){
            meshcore_settings.gps_enabled = true;
            meshcore_settings.gps_on_demand = true;

        }else if(button == objects.settings_gps_mode_periodic){
            meshcore_settings.gps_enabled = true;
            meshcore_settings.gps_on_demand = false;

            if(meshcore_settings.gps_interval_seconds == 0){
                meshcore_settings.gps_interval_seconds = meshcore::default_gps_interval_seconds;
            }

        }else if(button == objects.settings_gps_mode_continuos){
            meshcore_settings.gps_enabled = true;
            meshcore_settings.gps_on_demand = false;
            meshcore_settings.gps_interval_seconds = 0;

        }else{
            return;
        }

        meshcore::set_settings(meshcore_settings);
        refresh();
    }

    void SettingsGpsScreen::interval_cb(lv_event_t *event){
        auto *button = static_cast<lv_obj_t *>(lv_event_get_current_target(event));

        meshcore::NodeSettings meshcore_settings{};
        meshcore::get_settings(meshcore_settings);

        // Only adjustable in Periodic mode.
        if(!meshcore_settings.gps_enabled || meshcore_settings.gps_on_demand || meshcore_settings.gps_interval_seconds == 0) return;

        auto value = meshcore_settings.gps_interval_seconds;

        if(button == objects.settings_gps_interval_plus){
            auto it = std::upper_bound(gps_intervals.begin(), gps_intervals.end(), value);
            if(it == gps_intervals.end()) return;
            value = *it;

        }else if(button == objects.settings_gps_interval_minus){
            auto it = std::lower_bound(gps_intervals.begin(), gps_intervals.end(), value);
            if(it == gps_intervals.begin()) return;
            value = *(--it);

        }else{
            return;
        }

        meshcore_settings.gps_interval_seconds = value;

        if(meshcore::set_settings(meshcore_settings) == ESP_OK){
            ui_helpers::set_text(objects.settings_gps_interval_value, value, "s");
        }
    }

    void SettingsGpsScreen::timeout_cb(lv_event_t *event){
        auto *button = static_cast<lv_obj_t *>(lv_event_get_current_target(event));
        meshcore::NodeSettings meshcore_settings{};

        meshcore::get_settings(meshcore_settings);
        int64_t value = meshcore_settings.gps_timeout_seconds;

        if(button == objects.settings_gps_timeout_plus) value += 30;
        else if(button == objects.settings_gps_timeout_minus) value -= 30;
        else return;

        meshcore_settings.gps_timeout_seconds = value;
        ui_helpers::set_text(objects.settings_gps_timeout_value, meshcore_settings.gps_timeout_seconds, "s");
        meshcore::set_settings(meshcore_settings);
    }
}
