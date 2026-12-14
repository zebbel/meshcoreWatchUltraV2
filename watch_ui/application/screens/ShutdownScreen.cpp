#include "ShutdownScreen.h"
#include "Application.h"
#include "Display.h"
#include "Navigation.h"
#include "screens.h"
#include "watch_ui.h"
#include "esp_log.h"
#include <cstring>

namespace watch_ui::application {
    namespace {
        namespace power = services::power_service;
        constexpr char tag[] = "ShutdownScreen";
        bool confirmation_phase(power::Phase phase){ return phase == power::Phase::idle || phase == power::Phase::failed; }
        bool available(const power::Status &status){
            return status.battery_only && !status.ui_suspend_requested && confirmation_phase(status.phase);
        }
        bool set_enabled(lv_obj_t *object, bool enabled){
            if(lv_obj_has_state(object, LV_STATE_DISABLED) == !enabled) return false;
            if(enabled) lv_obj_remove_state(object, LV_STATE_DISABLED);
            else lv_obj_add_state(object, LV_STATE_DISABLED);
            return true;
        }
    }

    void ShutdownScreen::init(){
        if(!objects.shutdown || !objects.shutdown_confirm || !objects.shutdown_cancel || !objects.shutdown_status){
            ESP_LOGE(tag, "EEZ shutdown objects missing");
            return;
        }
        ready_ = true;
        // Bind once; the generated objects have permanent screen lifetime.
        lv_obj_add_event_cb(objects.shutdown_confirm, confirm_cb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(objects.shutdown_cancel, cancel_cb, LV_EVENT_CLICKED, this);
        set_enabled(objects.shutdown_confirm, false);
        ESP_LOGI(tag, "EEZ shutdown screen ready");
    }
    
    void ShutdownScreen::on_enter(){
        refresh(power::get_status());
    }

    void ShutdownScreen::on_wake(){
        refresh(power::get_status());
    }

    void ShutdownScreen::on_exit(){
        close();
    }

    bool ShutdownScreen::open(const power::Status &status){
        if(!ready_ || active_ || status.ui_suspend_requested ||
            !confirmation_phase(status.phase)) return false;
        active_ = true;
        requested_ = failed_ = false;
        previous_transaction_ = status.transaction;
        refresh(status);
        return true;
    }
    void ShutdownScreen::close(){
        active_ = requested_ = failed_ = false;
        if(ready_) set_enabled(objects.shutdown_confirm, false);
    }

    void ShutdownScreen::present(const char *message, bool confirm_enabled, bool cancel_enabled){
        if(!ready_ || !active_) return;
        bool changed = std::strcmp(lv_label_get_text(objects.shutdown_status), message) != 0;
        if(changed) lv_label_set_text(objects.shutdown_status, message);
        changed |= set_enabled(objects.shutdown_confirm, confirm_enabled);
        changed |= set_enabled(objects.shutdown_cancel, cancel_enabled);
        if(changed) (void)eez::request_refresh();
    }

    void ShutdownScreen::refresh(const power::Status &status){
        if(!active_) return;
        if(requested_){
            if(status.phase == power::Phase::failed && status.transaction != previous_transaction_){
                requested_ = false;
                failed_ = true;
                ESP_LOGW(tag, "Shutdown failed: %s; recovery=%s", esp_err_to_name(status.error), esp_err_to_name(status.recovery_error));
                present("Shutdown failed", false, true);
            }
            return;
        }
        if(failed_) return;
        if(available(status)) present("Power off watch?", true, true);
        else if(!confirmation_phase(status.phase))
            present("Shutdown in progress", false, true);
        else switch(status.shutdown_power){
            case power::ShutdownPower::external:
                present("Disconnect charger", false, true); break;
            case power::ShutdownPower::unavailable:
                present("Power status unavailable", false, true); break;
            default: present("Checking power status...", false, true); break;
        }
    }

    bool ShutdownScreen::accepts_input() const{
        if(!active_ || requested_) return false;
        const auto status = display::get_status();
        return status.state == display::State::awake && status.requested_awake && !status.shutdown_held && navigation::visible() == SCREEN_ID_SHUTDOWN && !navigation::is_transitioning();
    }

    void ShutdownScreen::confirm(){
        if(!accepts_input() || failed_) return;
        const auto status = power::get_status();
        if(!available(status)){ refresh(status); return; }
        previous_transaction_ = status.transaction;
        const auto result = power::request_shutdown();
        if(result != ESP_OK){
            failed_ = true;
            present("Shutdown refused", false, true);
            ESP_LOGW(tag, "Shutdown request refused: %s", esp_err_to_name(result));
        }else{
            requested_ = true;
            present("Shutting down...", false, false);
        }
        policy::shutdown_action_changed();
    }
    
    void ShutdownScreen::confirm_cb(lv_event_t *event){
        static_cast<ShutdownScreen *>(lv_event_get_user_data(event))->confirm();
    }

    void ShutdownScreen::cancel_cb(lv_event_t *event){
        auto *self = static_cast<ShutdownScreen *>(lv_event_get_user_data(event));
        if(self->accepts_input()) policy::dismiss_shutdown();
    }
}
