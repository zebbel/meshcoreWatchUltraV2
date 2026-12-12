#include "StatusOverlay.h"
#include "Display.h"
#include "UiBindings.h"
#include "screens.h"
#include "esp_log.h"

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
        if(!status.requested_awake || status.shutdown_held ||
            (status.state != display::State::awake && status.state != display::State::waking)) return;
        ui_bindings::refresh_status_overlay();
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
