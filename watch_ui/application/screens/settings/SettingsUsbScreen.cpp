#include "SettingsUsbScreen.h"
#include "UiHelpers.h"
#include "Navigation.h"
#include "USBStorageService.h"
#include "WatchSettings.h"
#include "screens.h"
#include <array>
#include <algorithm>

namespace watch_ui::application {
    namespace {
       
        namespace {
            void refresh(){
                namespace usb = services::usb_storage_service;
                const auto status = usb::get_status();

                const char *title = "";
                const char *detail = "";
                const char *action = "";
                const char *hint = "";
                uint32_t color = 0x22D3EE;
                bool enabled = false;

                switch(status.phase){
                    case usb::Phase::serial:
                        title = "Serial/JTAG";
                        detail = status.host_connected ? "PC connected" : "Connect a PC";
                        action = "Enable storage";
                        hint = status.error == ESP_OK ? "MeshCore will be suspended" : esp_err_to_name(status.error);
                        enabled = status.can_start;
                        break;

                    case usb::Phase::saving_settings:
                        title = "Preparing";
                        detail = "Saving settings";
                        action = "Cancel";
                        color = 0xFB923C;
                        enabled = true;
                        break;

                    case usb::Phase::preparing:
                        title = "Preparing";
                        detail = "Suspending MeshCore";
                        action = "Cancel";
                        color = 0xFB923C;
                        enabled = true;
                        break;

                    case usb::Phase::starting:
                        title = "Starting";
                        detail = "Switching USB mode";
                        action = "Cancel";
                        color = 0xFB923C;
                        enabled = true;
                        break;

                    case usb::Phase::storage:
                        title = "USB Storage active";
                        detail = "MeshCore suspended";
                        action = "Disable storage";
                        hint = "Safely eject on PC first";
                        color = 0x4ADE80;
                        enabled = true;
                        break;

                    case usb::Phase::stopping:
                        title = "Stopping";
                        detail = "Releasing SD card";
                        action = "Please wait";
                        color = 0xFB923C;
                        break;

                    case usb::Phase::resuming:
                        title = "Restoring";
                        detail = "Resuming MeshCore";
                        action = "Please wait";
                        color = 0xFB923C;
                        break;

                    case usb::Phase::fault:
                        title = "USB Error";
                        detail = esp_err_to_name(status.recovery_error != ESP_OK ? status.recovery_error : status.error);
                        action = "Retry recovery";
                        hint = "Check SD card before retry";
                        color = 0xF87171;
                        enabled = status.retry_available;
                        break;
                }

                ui_helpers::set_text(objects.settings_usb_status_label, title);
                ui_helpers::set_text(objects.settings_usb_detail_label, detail);
                ui_helpers::set_text(objects.settings_usb_action_label, action);
                ui_helpers::set_text(objects.settings_usb_hint, hint);
                ui_helpers::set_switch(objects.settings_usb_auto_switch, status.auto_enabled);

                lv_obj_set_style_text_color(objects.settings_usb_status_label, lv_color_hex(color), LV_PART_MAIN);

                if(enabled) lv_obj_remove_state(objects.settings_usb_action_button, LV_STATE_DISABLED);
                else lv_obj_add_state(objects.settings_usb_action_button, LV_STATE_DISABLED);

                if(status.phase == usb::Phase::serial) lv_obj_remove_state(objects.settings_usb_auto_switch, LV_STATE_DISABLED);
                else lv_obj_add_state(objects.settings_usb_auto_switch, LV_STATE_DISABLED);
            }
        }
    }

    void SettingsUsbScreen::init(){
        subscribe(EventType::UsbStorageStatusChanged);
        subscribe(EventType::Overflow);

        lv_obj_add_event_cb(objects.settings_usb_auto_switch, auto_cb, LV_EVENT_VALUE_CHANGED, nullptr);
        lv_obj_add_event_cb(objects.settings_usb_action_button, action_cb, LV_EVENT_CLICKED, nullptr);
    }

    void SettingsUsbScreen::on_enter(){
        refresh();
        refresh_pending = true;
    }

    esp_err_t SettingsUsbScreen::on_back() {
        return navigation::show(SCREEN_ID_SETTINGS);
    }

    void SettingsUsbScreen::on_wake(){
        on_enter();
    }

    bool SettingsUsbScreen::on_event(const UIEvent &event){
        if(event.type() == EventType::UsbStorageStatusChanged || event.type() == EventType::Overflow){
            refresh();
            refresh_pending = false;
            return true;
        }

        return false;
    }

    void SettingsUsbScreen::on_activity(const input::Activity &activity){
        if(!refresh_pending || navigation::visible() == navigation::none) return;

        refresh_pending = false;
        refresh();
    }

    void SettingsUsbScreen::auto_cb(lv_event_t *event){
        auto *obj = lv_event_get_target_obj(event);
        const bool enabled = lv_obj_has_state(obj, LV_STATE_CHECKED);
        auto settings = watch_ui::get_settings();
        settings.usb_auto_storage = enabled;

        auto err = watch_ui::set_settings(settings);
        if(err == ESP_OK) err = watch_ui::save_settings();
        if(err == ESP_OK) services::usb_storage_service::set_auto_enabled(enabled);
        else lv_label_set_text(objects.settings_usb_hint, esp_err_to_name(err));
    }

    void SettingsUsbScreen::action_cb(lv_event_t *event){
        namespace usb = services::usb_storage_service;

        const auto status = usb::get_status();
        esp_err_t err = ESP_OK;

        switch(status.phase){
            case usb::Phase::serial:
                if(!status.can_start) return;
                err = usb::request_start();
                break;

            case usb::Phase::saving_settings:
            case usb::Phase::preparing:
            case usb::Phase::starting:
            case usb::Phase::storage:
                services::usb_storage_service::request_stop();
                return;

            case usb::Phase::fault:
                if(status.retry_available) services::usb_storage_service::request_stop();
                return;

            default:
                return;
        }

        if(err != ESP_OK) lv_label_set_text(objects.settings_usb_hint, esp_err_to_name(err));
    }
}
