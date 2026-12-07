#include "OwnerInternal.h"
namespace meshcore::owner {
        esp_err_t owner_advert(bool flood){
            const auto &s=runtime->store.settings();
            const auto pos=select_position(s,platform);
            const auto e=runtime->engine.advertise(flood,pos.valid,pos.latitude_e6,pos.longitude_e6);
            take_state();++status.advert_operation_revision;status.advert_operation_result=e;give_state();
            return e;
        }
        bool owner_advert_path(const uint8_t *key,AdvertPath &out){return runtime->engine.advert_path(key,out);}
        bool owner_pop_discovery(DiscoveryEvent &out){return runtime->engine.pop_discovery(out);}
        void owner_discard_discovery(){runtime->engine.discard_discovery();}
        esp_err_t owner_send_private(const uint8_t *prefix,uint32_t ts,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out){
            return runtime->engine.send_private(prefix,ts,attempt,text,len,session,out);
        }
        esp_err_t owner_send_cli(const uint8_t *prefix,uint8_t type,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out){
            return runtime->engine.send_cli(prefix,type,attempt,text,len,session,out);
        }
        esp_err_t owner_send_channel(size_t index,uint32_t ts,const char *text,size_t len,uint32_t session){
            return runtime->engine.send_channel(index,ts,text,len,session);
        }
        bool owner_pop_confirmation(MessageConfirmation &out){return runtime->engine.pop_confirmation(out);}
        esp_err_t owner_advanced(const uint8_t *data,size_t len,uint32_t session,bool pos,int32_t lat,int32_t lon,AdvancedFrame &out){return runtime->engine.advanced_command(data,len,session,pos,lat,lon,out);}
        bool owner_pop_advanced(uint32_t session,AdvancedFrame &out){return runtime->engine.pop_advanced(session,out);}
        void owner_advanced_session(bool ready,uint32_t session){runtime->engine.advanced_session(ready,session);}
        bool owner_pop_data_push(uint32_t session,AdvancedFrame &out){return runtime->engine.pop_data_push(session,out);}
        bool owner_data_stats(CompanionDataStats &out){return runtime->engine.data_stats(out);}
        bool owner_next_sync(MessageSyncCandidate &out){return runtime->engine.next_companion_message(out);}
        bool owner_complete_sync(uint64_t id){
            take_state();const bool ok=runtime->engine.complete_companion_sync_locked(id);give_state();return ok;
        }
        esp_err_t owner_settings(const NodeSettings &s){detail::DataCommand d{};d.operation=DataOperation::settings;d.settings=s;return dispatch_data(d);}
        esp_err_t owner_upsert(const ContactRecord &c){detail::DataCommand d{};d.operation=DataOperation::upsert_contact;d.contact=c;return dispatch_data(d);}
        esp_err_t owner_delete(const uint8_t *key){detail::DataCommand d{};d.operation=DataOperation::delete_contact;std::memcpy(d.contact.public_key,key,32);return dispatch_data(d);}
        esp_err_t owner_channel(size_t i,const ChannelConfig &c){detail::DataCommand d{};d.operation=DataOperation::set_channel;d.index=i;d.channel=c;const auto err=dispatch_data(d);meshcore_port::crypto::wipe(&d.channel,sizeof(d.channel));return err;}
        esp_err_t owner_scope(const storage::ScopeConfig &scope){
            const auto now=scheduler::now_us();take_state();
            const auto err=runtime->store.set_scope(scope,now);
            data_result=err;last_data_operation=DataOperation::settings;++data_revision;
            copy_storage_status_locked();give_state();return err;
        }
        RadioStatus owner_radio_status(){return runtime->radio.status();}
        esp_err_t owner_delete_channel(size_t i){detail::DataCommand d{};d.operation=DataOperation::delete_channel;d.index=i;return dispatch_data(d);}
        bool owner_sign(const uint8_t *data,size_t len,uint8_t *sig){
            if(!data||!sig||len>companion::SigningSession::capacity||!identity_snapshot.valid)return false;
            runtime->identity.sign(sig,data,int(len));return true;
        }
        bool owner_export_identity(uint8_t *out){return out&&identity_snapshot.valid&&runtime->identity.writeTo(out,64)==64;}
        uint32_t owner_pin(){return runtime->prefs.pin;}
        esp_err_t owner_set_pin(uint32_t pin){
            if(!runtime->engine.storage_safe()||runtime->radio.irq_pending())return ESP_ERR_INVALID_STATE;
            auto next=runtime->prefs;next.pin=pin;const auto err=storage::save_device_preferences(next);
            if(err==ESP_OK)runtime->prefs=next;
            meshcore_port::crypto::wipe(&next,sizeof(next));return err;
        }
        esp_err_t owner_set_tz(int tz){
            if(!storage::valid_timezone_quarters(tz))return ESP_ERR_INVALID_ARG;
            if(!runtime->engine.storage_safe()||runtime->radio.irq_pending())return ESP_ERR_INVALID_STATE;
            auto next=runtime->prefs;next.timezone_quarters=int8_t(tz);const auto err=storage::save_device_preferences(next);
            if(err==ESP_OK){runtime->prefs=next;runtime->engine.set_cli_timezone_quarters(next.timezone_quarters);}
            meshcore_port::crypto::wipe(&next,sizeof(next));return err;
        }
        esp_err_t owner_set_ble_name(const char *name){
            if(!storage::valid_ble_name(name))return ESP_ERR_INVALID_ARG;
            if(!runtime->engine.storage_safe()||runtime->radio.irq_pending())return ESP_ERR_INVALID_STATE;
            auto next=runtime->prefs;
            if(!storage::assign_ble_name(next.ble_name,name)){meshcore_port::crypto::wipe(&next,sizeof(next));return ESP_ERR_INVALID_ARG;}
            const auto err=storage::save_device_preferences(next);
            if(err==ESP_OK)runtime->prefs=next;
            // Deliberately do not change the boot-latched name or active transport.
            meshcore_port::crypto::wipe(&next,sizeof(next));return err;
        }
        size_t owner_cli(const char *command,char *reply,size_t cap){
            cli::Context ctx{runtime->store.settings()};ctx.timezone_quarters=runtime->prefs.timezone_quarters;
            char ble_name[storage::ble_name_capacity]{};
            if(storage::resolve_ble_name(ble_name,runtime->prefs.ble_name,identity_snapshot.public_key))ctx.ble_name=ble_name;
            ctx.set_ble_name=[](void *,const char *name){return owner_set_ble_name(name);};
            ctx.apply=[](void *,const NodeSettings &s){return owner_settings(s);};
            ctx.pin=[](void *,uint32_t pin){return owner_set_pin(pin);};
            ctx.tz=[](void *,int tz){return owner_set_tz(tz);};
            ctx.reboot=[](void *){return owner_reboot();};
            ctx.power_off=[](void *){return owner_power_off();};
            // Only the authenticated local companion binds these callbacks.
            ctx.gps_status=platform.gps_status;
            ctx.request_gps_position=platform.request_gps_position;
            ctx.request_gps_sync=platform.request_gps_sync;
            return cli::run(ctx,command,reply,cap);
        }
        CompanionHost make_host(){
            CompanionHost host{runtime->store,identity_snapshot,platform};
            host.set_settings=owner_settings;
            host.upsert_contact=owner_upsert;
            host.delete_contact=owner_delete;
            host.set_channel=owner_channel;
            host.delete_channel=owner_delete_channel;
            host.set_scope=owner_scope;
            host.radio_status=owner_radio_status;
            host.advertise=owner_advert;
            host.advert_path=owner_advert_path;
            host.pop_discovery=owner_pop_discovery;
            host.discard_discovery=owner_discard_discovery;
            host.send_private=owner_send_private;
            host.send_channel=owner_send_channel;
            host.pop_confirmation=owner_pop_confirmation;
            host.next_sync_message=owner_next_sync;
            host.complete_sync_message=owner_complete_sync;
            host.advanced_command=owner_advanced;
            host.pop_advanced=owner_pop_advanced;
            host.advanced_session=owner_advanced_session;
            host.pop_data_push=owner_pop_data_push;
            host.data_stats=owner_data_stats;
            host.send_cli=owner_send_cli;
            host.sign_data=owner_sign;
            host.export_identity=owner_export_identity;
            host.import_identity=owner_import_identity;
            host.configured_pin=owner_pin;
            host.set_pin=owner_set_pin;
            host.run_cli=owner_cli;
            host.reboot=owner_reboot;
            host.lifecycle_pending=owner_lifecycle_pending;
            host.factory_reset=owner_factory_reset;
            host.shutdown_draining=power::admission_frozen;
            return host;
        }
}
