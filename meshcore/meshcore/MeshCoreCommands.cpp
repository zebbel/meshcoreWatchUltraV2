#include "OwnerInternal.h"
#include "SettingsPolicy.h"
namespace meshcore::owner {
        esp_err_t activate_companion(CompanionOperation op){
            runtime->engine.discard_discovery();
            companion_result=op==CompanionOperation::start?runtime->companion.start(identity_snapshot,wake_owner,runtime->boot_pin,runtime->boot_ble_name):runtime->companion.stop();
            last_companion_operation=op;++companion_revision;return companion_result;
        }
        esp_err_t load_dataset(){
            if(runtime->store.status().loaded) return ESP_ERR_INVALID_STATE;
            const auto err=runtime->store.load(scheduler::now_us());
            if(err==ESP_OK){
                // Independent startup attempts: one peripheral failing must not
                // prevent the other from becoming operational.
                operation_result=runtime->radio.configure(runtime->store.settings().radio);
                if(operation_result==ESP_OK){
                    runtime->radio.setCADEnabled(runtime->store.settings().cad_enabled);
                    operation_result=runtime->radio.start();
                }
                last_operation=RadioOperation::start;++operation_revision;
                if(operation_result!=ESP_OK) ESP_LOGW(tag,"Automatic LoRa start failed: %s",esp_err_to_name(operation_result));
                runtime->engine.activate();
                publish_engine_status();
                log_memory("Before BLE");
                const auto ble_error=activate_companion(CompanionOperation::start);
                if(ble_error!=ESP_OK) ESP_LOGW(tag,"Automatic companion start failed: %s",esp_err_to_name(ble_error));
                log_memory("After BLE request");
            }
            return err;
        }
        esp_err_t dispatch_data(const detail::DataCommand &data){
            esp_err_t result=ESP_OK;
            // Potential I/O stays outside the snapshot lock. The data mutation
            // and its revision/result are published together under the lock.
            if(data.operation==DataOperation::reload){
                result=load_dataset();
            }else if(!runtime->store.status().loaded){
                result=ESP_ERR_INVALID_STATE;
            }else if(data.operation==DataOperation::settings){
                if(!storage::Store::valid_settings(data.settings)) result=ESP_ERR_INVALID_ARG;
                else if(runtime->engine.busy() && data.settings.airtime_factor_milli!=runtime->store.settings().airtime_factor_milli) result=ESP_ERR_INVALID_STATE;
                else if(!storage::same_radio(runtime->store.settings().radio,data.settings.radio)) result=runtime->engine.busy()?ESP_ERR_INVALID_STATE:runtime->radio.configure(data.settings.radio);
                if(result==ESP_OK) runtime->radio.setCADEnabled(data.settings.cad_enabled);
            }
            const auto now=scheduler::now_us();
            take_state();
            if(result==ESP_OK){
                switch(data.operation){
                    case DataOperation::reload: break; // already loaded outside lock
                    case DataOperation::settings:
                        result=runtime->store.set_settings(data.settings,now);
                        if(result==ESP_OK)runtime->engine.set_retention_locked(runtime->store.settings().message_retention_seconds);
                        break;
                    case DataOperation::set_repeater_retention:
                    case DataOperation::set_repeater_cleanup_interval: {
                        // Merge only the requested field into current owner settings;
                        // never overwrite unrelated fields from a stale UI snapshot.
                        auto next=runtime->store.settings();
                        if(data.operation==DataOperation::set_repeater_retention)
                            next.repeater_retention_seconds=data.settings.repeater_retention_seconds;
                        else next.repeater_cleanup_interval_seconds=data.settings.repeater_cleanup_interval_seconds;
                        result=runtime->store.set_settings(next,now);
                        break;
                    }
                    case DataOperation::upsert_contact: result=runtime->store.upsert_contact(data.contact,now); break;
                    case DataOperation::delete_contact: result=runtime->store.delete_contact(data.contact.public_key,now); break;
                    case DataOperation::set_channel: result=runtime->store.set_channel(data.index,data.channel,now); break;
                    case DataOperation::delete_channel: result=runtime->store.delete_channel(data.index,now); break;
                    default: result=ESP_ERR_INVALID_ARG; break;
                }
            }
            data_result=result; last_data_operation=data.operation; ++data_revision;
            copy_storage_status_locked();
            give_state();return result;
        }
        esp_err_t dispatch_inbox(const detail::InboxCommand &c){
            // Retention changes use the latest owner settings, not a stale UI copy.
            esp_err_t result=ESP_OK;
            if(c.operation==InboxOperation::set_retention){
                detail::DataCommand d{};d.operation=DataOperation::settings;d.settings=runtime->store.settings();
                d.settings.message_retention_seconds=c.seconds;result=dispatch_data(d);
            }
            take_state();
            switch(c.operation){
                case InboxOperation::mark_message_read:
                    if(!runtime->engine.mark_message_read(c.message_id))result=ESP_ERR_NOT_FOUND;
                    break;
                case InboxOperation::mark_conversation_read:
                    if(!runtime->engine.mark_conversation_read(c.conversation))result=ESP_ERR_NOT_FOUND;
                    break;
                case InboxOperation::reset_new_counter: runtime->engine.reset_new_message_counter();break;
                case InboxOperation::set_retention: break;
                default: result=ESP_ERR_INVALID_ARG;break;
            }
            last_inbox_operation=c.operation;inbox_operation_result=result;++inbox_operation_revision;
            give_state();return result;
        }
        esp_err_t dispatch(const Command &command,uint64_t &message_id){
            message_id=0;
            if(command.text.length){
                MessageSendResult sent{};
                const auto result=runtime->engine.send_local_text(command.text.recipient,
                    command.text.text,command.text.length,sent);
                if(result==ESP_OK)message_id=sent.message_id;
                return result;
            }
            if(command.inbox.operation!=InboxOperation::none)return dispatch_inbox(command.inbox);
            if(command.advert)return owner_advert(command.flood);
            if(command.companion!=CompanionOperation::none){
                if(command.companion==CompanionOperation::start&&!runtime->store.status().loaded){
                    companion_result=ESP_ERR_INVALID_STATE;last_companion_operation=command.companion;++companion_revision;
                }else activate_companion(command.companion);
                return companion_result;
            }
            if(command.data.operation!=DataOperation::none)return dispatch_data(command.data);
            esp_err_t result = ESP_ERR_INVALID_ARG;
            // Preserve upstream Dispatcher ownership through a pending TX.
            // Caller may retry after engine pool is free; no raw completion path.
            if(runtime->engine.busy() && command.operation!=RadioOperation::none){
                ++operation_revision;last_operation=command.operation;operation_result=ESP_ERR_INVALID_STATE;return operation_result;
            }
            switch(command.operation){
                case RadioOperation::configure: {
                    if(!runtime->store.status().loaded){ result=ESP_ERR_INVALID_STATE; break; }
                    // Preserve explicit configure semantics even for the same profile.
                    result=runtime->radio.configure(command.config);
                    if(result==ESP_OK){
                        auto settings=runtime->store.settings(); settings.radio=command.config;
                        const auto now=scheduler::now_us();
                        take_state();
                        result=runtime->store.set_settings(settings,now);
                        copy_storage_status_locked();
                        give_state();
                    }
                    break;
                }
                case RadioOperation::start: result = runtime->store.status().loaded ? runtime->radio.start() : ESP_ERR_INVALID_STATE; break;
                case RadioOperation::stop: result = runtime->radio.stop(); break;
                case RadioOperation::restart: result = runtime->store.status().loaded ? runtime->radio.restart() : ESP_ERR_INVALID_STATE; break;
                case RadioOperation::none: break;
            }
            ++operation_revision;
            last_operation = command.operation;
            operation_result = result;
            return result;
        }

}
