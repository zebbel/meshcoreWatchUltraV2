#include "ShutdownScreen.h"
#include "Application.h"
#include "Display.h"
#include "Buttons.h"
#include "Navigation.h"
#include "UiHelpers.h"
#include "screens.h"
#include "watch_ui.h"
#include "esp_log.h"

namespace watch_ui::application {
    namespace {
        namespace power = services::power_service;
        constexpr char tag[] = "ShutdownScreen";
        constexpr TimerId confirmation_timer = 1;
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
        // Bind once; the generated objects have permanent screen lifetime.
        lv_obj_add_event_cb(objects.shutdown_confirm, confirm_cb, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(objects.shutdown_cancel, cancel_cb, LV_EVENT_CLICKED, this);
        ui_helpers::set_enabled(objects.shutdown_confirm, false);
        ui_helpers::set_enabled(objects.shutdown_cancel, false);
        subscribe(EventType::PowerStatusChanged);
        subscribe(EventType::Overflow);
        ESP_LOGI(tag, "EEZ shutdown screen ready");
    }

    void ShutdownScreen::on_enter(){
        // Only an admitted long-POWER request can open a confirmation.
        return_context_ = policy::take_shutdown_return();
        const auto status = power::get_status();
        if(return_context_.page == navigation::none || !ready_ || status.ui_suspend_requested || !confirmation_phase(status.phase)){
            (void)policy::return_from_shutdown(return_context_);
            return;
        }
        active_ = true;
        requested_ = failed_ = pointer_held_ = false;
        previous_transaction_ = status.transaction;
        boot_sequence_ = hardware::buttons::get_status().boot.press_sequence;
        refresh(status);
        arm_timeout();
    }

    void ShutdownScreen::on_wake(){
        refresh(power::get_status());
        arm_timeout();
    }

    void ShutdownScreen::on_sleep(){
        pointer_held_ = false;
        stop_timeout();
    }

    void ShutdownScreen::on_exit(){
        close();
    }

    void ShutdownScreen::close(){
        stop_timeout();
        active_ = requested_ = failed_ = pointer_held_ = false;
        return_context_ = {};
        if(ready_){
            ui_helpers::set_enabled(objects.shutdown_confirm, false);
            ui_helpers::set_enabled(objects.shutdown_cancel, false);
        }
    }

    void ShutdownScreen::stop_timeout(){
        if(is_timer_running(confirmation_timer)) (void)stop_timer(confirmation_timer);
    }

    void ShutdownScreen::arm_timeout(){
        if(!active_ || requested_ || pointer_held_) return;
        const auto result = start_timer(confirmation_timer, get_settings().shutdown_confirmation_timeout_ms, false, TimerMode::ScreenVisible);
        if(result != ESP_OK) ESP_LOGW(tag, "Confirmation timer: %s", esp_err_to_name(result));
    }

    void ShutdownScreen::on_activity(const input::Activity &activity){
        if(!active_){
            // Retry an aborted entry if a concurrent hold rejected its return.
            (void)policy::return_from_shutdown(return_context_);
            return;
        }
        const bool was_held = pointer_held_;
        const bool visible = navigation::visible() == SCREEN_ID_SHUTDOWN;
        pointer_held_ = visible && activity.pointer_held;

        // Reconcile on the existing owner pass, even when no event was queued
        // or a failed shutdown has left the selected screen temporarily asleep.
        refresh(power::get_status());
        if(requested_) return;
        // An open, unaccepted prompt stays visible, including after a hold
        // that canceled an uncommitted return. Never wake an accepted shutdown.
        const auto status = display::get_status();
        if(!status.shutdown_held && !status.requested_awake) (void)display::wake();
        if(activity.key){
            const auto boot = hardware::buttons::get_status().boot;
            const bool boot_press = boot.level_known && boot.press_sequence != boot_sequence_;
            boot_sequence_ = boot.press_sequence;
            if(boot_press){
                cancel();
                return;
            }
        }
        if(pointer_held_) stop_timeout();
        else if(was_held || (visible && activity.touch_activity)) arm_timeout();
    }

    bool ShutdownScreen::on_event(const UIEvent &event){
        switch(event.type()){
            case EventType::PowerStatusChanged:
            case EventType::Overflow:
                refresh(power::get_status());
                return true;
            default: return false;
        }
    }

    void ShutdownScreen::on_timer(TimerId id){
        if(id == confirmation_timer && !pointer_held_ && accepts_input()) cancel(true);
    }

    void ShutdownScreen::present(const char *message, bool confirm_enabled, bool cancel_enabled){
        if(!ready_ || !active_) return;
        bool changed = ui_helpers::set_text(objects.shutdown_status, message);
        changed |= ui_helpers::set_enabled(objects.shutdown_confirm, confirm_enabled);
        changed |= ui_helpers::set_enabled(objects.shutdown_cancel, cancel_enabled);
        if(changed) (void)eez::request_refresh();
    }

    void ShutdownScreen::refresh(const power::Status &status){
        if(!active_) return;
        if(requested_){
            if(status.phase == power::Phase::failed && status.transaction != previous_transaction_){
                requested_ = false;
                failed_ = true;
                // Input retained during the power hold cannot cancel the recovered page.
                boot_sequence_ = hardware::buttons::get_status().boot.press_sequence;
                ESP_LOGW(tag, "Shutdown failed: %s; recovery=%s", esp_err_to_name(status.error), esp_err_to_name(status.recovery_error));
                present("Shutdown failed", false, true);
                arm_timeout();
            }
            return;
        }
        if(failed_) return;
        if(available(status)) present("Power off watch?", true, true);
        else if(!confirmation_phase(status.phase)) present("Shutdown in progress", false, true);
        else switch(status.shutdown_power){
            case power::ShutdownPower::external: present("Disconnect charger", false, true); break;
            case power::ShutdownPower::unavailable: present("Power status unavailable", false, true); break;
            default: present("Checking power status...", false, true); break;
        }
    }

    bool ShutdownScreen::accepts_input() const{
        if(!active_ || requested_) return false;
        const auto status = display::get_status();
        return status.state == display::State::awake && status.requested_awake && !status.shutdown_held &&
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
            arm_timeout();
        }else{
            requested_ = true;
            stop_timeout();
            present("Shutting down...", false, false);
        }
    }

    void ShutdownScreen::cancel(bool timed_out){
        if(!active_ || requested_) return;
        const auto result = policy::return_from_shutdown(return_context_, timed_out);
        // Stop on actual exit, not on request acceptance. A hold may discard
        // the queued departure. Rearm if the one-shot has already expired.
        if(result != ESP_OK || !is_timer_running(confirmation_timer)) arm_timeout();
    }

    void ShutdownScreen::confirm_cb(lv_event_t *event){
        static_cast<ShutdownScreen *>(lv_event_get_user_data(event))->confirm();
    }

    void ShutdownScreen::cancel_cb(lv_event_t *event){
        auto *self = static_cast<ShutdownScreen *>(lv_event_get_user_data(event));
        if(self->accepts_input()) self->cancel();
    }
}
