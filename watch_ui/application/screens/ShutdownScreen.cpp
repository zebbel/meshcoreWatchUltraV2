#include "ShutdownScreen.h"
#include "Display.h"
#include "Input.h"
#include "UiHelpers.h"
#include "screens.h"
#include "watch_ui.h"
#include "esp_log.h"

namespace watch_ui::application {
    namespace {
        namespace power = services::power_service;
        constexpr char tag[] = "ShutdownScreen";
        bool confirmation_phase(power::Phase phase){ return phase == power::Phase::idle || phase == power::Phase::failed; }
        bool available(const power::Status &status){
            return status.battery_only && !status.ui_suspend_requested && confirmation_phase(status.phase);
        }
    }

    void ShutdownScreen::init(){
        if(!objects.shutdown || !objects.shutdown_confirm || !objects.shutdown_cancel || !objects.shutdown_status){
            ESP_LOGE(tag, "EEZ shutdown objects missing");
            return;
        }
        ready_ = true;
        lv_obj_add_event_cb(objects.shutdown_confirm, confirm_cb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(objects.shutdown_cancel, cancel_cb, LV_EVENT_CLICKED, this);
        ui_helpers::set_enabled(objects.shutdown_confirm, false);
        subscribe(EventType::PowerStatusChanged);
        subscribe(EventType::Overflow);
    }

    void ShutdownScreen::on_enter(){
        previous_page_ = navigation::previous();
        requested_ = failed_ = false;
        refresh(power::get_status());
    }

    void ShutdownScreen::on_wake(){ refresh(power::get_status()); }

    bool ShutdownScreen::on_event(const UIEvent &event){
        switch(event.type()){
            case EventType::PowerStatusChanged:
            case EventType::Overflow:
                refresh(power::get_status());
                return true;
            default: return false;
        }
    }

    void ShutdownScreen::present(const char *message, bool confirm_enabled, bool cancel_enabled){
        if(!ready_) return;
        bool changed = ui_helpers::set_text(objects.shutdown_status, message);
        changed |= ui_helpers::set_enabled(objects.shutdown_confirm, confirm_enabled);
        changed |= ui_helpers::set_enabled(objects.shutdown_cancel, cancel_enabled);
        if(changed) (void)eez::request_refresh();
    }

    void ShutdownScreen::refresh(const power::Status &status){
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
        else if(!confirmation_phase(status.phase) || status.ui_suspend_requested) present("Shutdown in progress", false, false);
        else switch(status.shutdown_power){
            case power::ShutdownPower::external: present("Disconnect charger", false, true); break;
            case power::ShutdownPower::unavailable: present("Power status unavailable", false, true); break;
            default: present("Checking power status...", false, true); break;
        }
    }

    bool ShutdownScreen::accepts_input() const{
        const auto status = display::get_status();
        return ready_ && !requested_ && status.state == display::State::awake && status.requested_awake && !status.shutdown_held &&
            navigation::visible() == SCREEN_ID_SHUTDOWN && navigation::requested() == SCREEN_ID_SHUTDOWN && !navigation::is_transitioning();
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
    }

    esp_err_t ShutdownScreen::on_back(){
        if(!accepts_input()) return ESP_ERR_INVALID_STATE;
        const auto next = previous_page_ == navigation::none || previous_page_ == SCREEN_ID_SHUTDOWN || previous_page_ == SCREEN_ID_STATUS_OVERLAY ?
            static_cast<navigation::ScreenId>(SCREEN_ID_INFO) : previous_page_;
        const auto result = navigation::show(next);
        if(result == ESP_OK) (void)input::request_activity_update();
        return result;
    }

    void ShutdownScreen::confirm_cb(lv_event_t *event){
        static_cast<ShutdownScreen *>(lv_event_get_user_data(event))->confirm();
    }

    void ShutdownScreen::cancel_cb(lv_event_t *event){
        (void)static_cast<ShutdownScreen *>(lv_event_get_user_data(event))->on_back();
    }
}
