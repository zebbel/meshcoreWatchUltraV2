#include "StatusBar.h"
#include "Display.h"
#include "UiBindings.h"
#include "screens.h"
#include "esp_log.h"

namespace watch_ui::application::status_bar{
    namespace{
        constexpr char tag[] = "StatusBar";
        bool ready = false;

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
    }

    void init(){
        if(ready) return;
        auto *wrapper = objects.status_bar;
        auto *layer = lv_layer_top();
        if(!wrapper || !layer || !objects.status_bar_host || lv_obj_get_parent(wrapper) != objects.status_bar_host){
            ESP_LOGE(tag, "EEZ status bar host or wrapper missing");
            return;
        }
        // EEZ exports the background and four indicators as siblings under obj1.
        // Moving only obj1__status_bar would leave all indicators on the host page.
        lv_obj_t *const widgets[] = {objects.status_bar__status_battery_text, objects.status_bar__status_battery_level, objects.status_bar__status_charging_icon, objects.status_bar__status_bluetooth_icon, objects.status_bar__status_gps_icon};
        for(auto *widget : widgets){
            if(!widget || lv_obj_get_parent(widget) != wrapper){
                ESP_LOGE(tag, "EEZ status bar widget missing or unexpected parent");
                return;
            }
        }
        make_passive(wrapper);
        lv_obj_set_parent(wrapper, layer);
        if(lv_obj_get_parent(wrapper) != layer){
            ESP_LOGE(tag, "Cannot move status bar to top layer");
            return;
        }
        lv_obj_align(wrapper, LV_ALIGN_TOP_MID, 0, 0);
        ready = true;
    }

    void refresh(){
        if(!ready) return;
        const auto status = display::get_status();
        if(!status.requested_awake || status.shutdown_held ||
            (status.state != display::State::awake && status.state != display::State::waking)) return;
        ui_bindings::refresh_status_bar();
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
        if(visible){
            lv_obj_remove_flag(objects.status_bar, LV_OBJ_FLAG_HIDDEN);
            refresh();
        }else{
            lv_obj_add_flag(objects.status_bar, LV_OBJ_FLAG_HIDDEN);
        }
    }
}
