#include "OwnerInternal.h"
namespace meshcore::owner {
        bool owner_lifecycle_pending(){return runtime->lifecycle_pending;}
        void set_lifecycle(bool pending){take_state();runtime->lifecycle_pending=pending;give_state();}
        // Synchronous preflight; reject busy and let the authenticated app retry.
        // No shutdown while Dispatcher holds packets or an ACK/request window.
        esp_err_t prepare_lifecycle(bool &was_receiving){
            const bool safe=!runtime->lifecycle_pending&&runtime->engine.storage_safe()&&!runtime->radio.irq_pending()&&runtime->radio.deadline_us()<0;
            return lifecycle::prepare(safe,
                [](){take_state();const bool queued=runtime->commands.size()!=0;if(!queued)runtime->lifecycle_pending=true;give_state();return !queued;},
                [](){const auto err=runtime->store.flush(scheduler::now_us());publish_storage_status();return err;},
                [](){return runtime->radio.irq_pending();},
                [&](){
                    was_receiving=runtime->radio.status().available;
                    if(!was_receiving)return ESP_OK;
                    const auto e=runtime->radio.stop();
                    last_operation=RadioOperation::stop;operation_result=e;++operation_revision;
                    if(e!=ESP_OK)ESP_LOGE(tag,"Lifecycle radio stop failed: %s",esp_err_to_name(e));
                    return e;
                },
                [](){set_lifecycle(false);});
        }
        constexpr char bond_consumer[]="MeshCoreCompanion";
        // Retry at reset acceptance if earlier ordinary tracking was skipped.
        void remember_current_bond(){
            const auto link=runtime->companion.status();
            if(!link.ready||!link.authenticated){runtime->bond_record_attempted=false;return;}
            if(runtime->lifecycle_pending||!runtime->engine.storage_safe()||runtime->radio.irq_pending())return;
            if(runtime->bond_record_attempted&&runtime->bond_record_generation==link.session_generation)return;
            runtime->bond_record_attempted=true;runtime->bond_record_generation=link.session_generation;
            const auto e=hardware::bluetooth::remember_exclusive_bond(bond_consumer,link.session_generation);
            if(e!=ESP_OK)ESP_LOGW(tag,"Exclusive bond not recorded: %s",esp_err_to_name(e));
        }
        esp_err_t restore_radio(bool was_receiving){
            if(!was_receiving)return ESP_OK;
            const auto e=runtime->radio.start();
            last_operation=RadioOperation::start;operation_result=e;++operation_revision;
            if(e!=ESP_OK)ESP_LOGE(tag,"Lifecycle radio recovery failed: %s",esp_err_to_name(e));
            return e;
        }
        esp_err_t abandon_lifecycle(bool was_receiving,esp_err_t reason){
            const auto recovery=restore_radio(was_receiving);
            ESP_LOGW(tag,"Lifecycle abandoned: operation=%s recovery=%s",esp_err_to_name(reason),esp_err_to_name(recovery));
            take_state();status.last_error=recovery==ESP_OK?reason:recovery;give_state();
            set_lifecycle(false);
            return recovery==ESP_OK?reason:recovery;
        }
        esp_err_t owner_reboot(){bool was=false;return prepare_lifecycle(was);}
        esp_err_t owner_power_off(){
            bool was=false;const auto e=prepare_lifecycle(was);if(e!=ESP_OK)return e;
            if(hardware::sd::get_consumer_count()!=0||hardware::bluetooth::get_status().active_consumers!=1){
                return abandon_lifecycle(was,ESP_ERR_INVALID_STATE);
            }
            runtime->shutdown_was_receiving=was;runtime->poweroff_pending=true;return ESP_OK;
        }
        esp_err_t owner_factory_reset(){
            const auto s=runtime->store.status();
            if(!s.loaded||!s.card_known)return ESP_ERR_INVALID_STATE;
            bool was=false;auto e=prepare_lifecycle(was);if(e!=ESP_OK)return e;
            // No destructive writes until current peer ownership is proved.
            e=hardware::bluetooth::remember_exclusive_bond(bond_consumer,runtime->companion.status().session_generation);
            if(e==ESP_OK)e=hardware::bluetooth::verify_exclusive_bonds(bond_consumer);
            if(e==ESP_OK)e=storage::check_reset_sd(s.card_serial);
            if(e!=ESP_OK)return abandon_lifecycle(was,e);
            e=storage::begin_reset({s.card_serial});
            // Even if commit returned an ambiguous failure, stay frozen and
            // reboot. Boot will either find the journal or retain the old data.
            return e;
        }
        esp_err_t regenerate_reset_identity(){
            // Old identity may already have been replaced during an interrupted
            // recovery. Never activate either until the journal is cleared.
            mesh::LocalIdentity previous;
            const auto e=storage::load_identity(previous);
            uint8_t public_key[32]{};if(e==ESP_OK)std::memcpy(public_key,previous.pub_key,sizeof(public_key));
            meshcore_port::crypto::wipe(&previous,sizeof(previous));
            return storage::generate_reset_identity(runtime->rng,e==ESP_OK?public_key:nullptr,storage::save_imported_identity);
        }
        esp_err_t recover_pending_reset(){
            storage::ResetJournal j{};bool pending=false;
            const auto read=storage::read_reset_journal(j,pending);
            if(read!=ESP_OK||!pending)return read;
            ESP_LOGI(tag,"Recovering committed MeshCore reset");
            const auto e=storage::recover_reset(j,storage::check_reset_sd,
                [](){return hardware::bluetooth::forget_exclusive_bonds(bond_consumer);},storage::reset_owned_sd,
                [](){return storage::save_device_preferences({});},regenerate_reset_identity,storage::finish_reset);
            if(e==ESP_OK)ESP_LOGI(tag,"MeshCore reset completed; default dataset will be loaded");
            else ESP_LOGE(tag,"Reset recovery incomplete: %s; RF/BLE remain off; reboot with original SD",esp_err_to_name(e));
            return e;
        }
        esp_err_t owner_import_identity(const uint8_t *key){
            if(!key||!mesh::LocalIdentity::validatePrivateKey(key))return ESP_ERR_INVALID_ARG;
            bool was=false;auto err=prepare_lifecycle(was);if(err!=ESP_OK)return err;
            err=storage::save_imported_identity(key);
            // Even on an ambiguous commit error, never run with potentially
            // different persisted identity. If the old record is verified,
            // restore radio; otherwise reboot into the committed record/fault.
            if(err==ESP_OK)return ESP_OK;
            mesh::LocalIdentity persisted;const auto read=storage::load_identity(persisted);
            uint8_t persisted_key[64]{},active_key[64]{};
            const bool unchanged=read==ESP_OK&&persisted.writeTo(persisted_key,sizeof(persisted_key))==sizeof(persisted_key)&&
                runtime->identity.writeTo(active_key,sizeof(active_key))==sizeof(active_key)&&!std::memcmp(persisted_key,active_key,sizeof(active_key));
            meshcore_port::crypto::wipe(persisted_key,sizeof(persisted_key));meshcore_port::crypto::wipe(active_key,sizeof(active_key));
            meshcore_port::crypto::wipe(&persisted,sizeof(persisted));
            if(unchanged)return abandon_lifecycle(was,err);
            return err;
        }
        void complete_lifecycle(){
                if(runtime->lifecycle_pending&&runtime->companion.response_idle()){
                    // The response either reached the Bluetooth stack or was
                    // abandoned on failure/disconnect/timeout. No more commands.
                    const auto ble_error=runtime->companion.stop();
                    companion_result=ble_error;last_companion_operation=CompanionOperation::stop;++companion_revision;
                    if(!runtime->poweroff_pending){
                        if(ble_error!=ESP_OK)ESP_LOGW(tag,"BLE cleanup before reboot failed: %s",esp_err_to_name(ble_error));
                        esp_restart();
                    }
                    // A real shutdown requires released SD and BLE resources.
                    // Never substitute sleep or reboot for a failed PMU request.
                    auto e=ble_error;
                    if(e==ESP_OK&&(hardware::sd::get_consumer_count()!=0||hardware::bluetooth::get_status().active_consumers!=0))e=ESP_ERR_INVALID_STATE;
                    if(e==ESP_OK){
                        e=hardware::axp2101::power_off();
                        vTaskDelay(pdMS_TO_TICKS(1000));
                        if(e==ESP_OK)e=ESP_ERR_TIMEOUT;
                    }
                    ESP_LOGE(tag,"Power-off did not complete: %s; recovering services",esp_err_to_name(e));
                    runtime->poweroff_pending=false;
                    const auto radio_recovery=restore_radio(runtime->shutdown_was_receiving);
                    const auto ble_recovery=ble_error==ESP_OK?activate_companion(CompanionOperation::start):ble_error;
                    if(ble_recovery!=ESP_OK)ESP_LOGE(tag,"Lifecycle BLE recovery failed: %s",esp_err_to_name(ble_recovery));
                    if(radio_recovery!=ESP_OK)e=radio_recovery;else if(ble_recovery!=ESP_OK)e=ble_recovery;
                    runtime->bond_record_attempted=false;
                    take_state();status.last_error=e;give_state();
                    set_lifecycle(false);
                }
        }
}
