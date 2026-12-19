#include "StorageCodec.h"
namespace meshcore::storage {
    using namespace internal;
    esp_err_t Store::load_files(uint8_t &missing){
        auto err=load_settings();
        if(err==ESP_ERR_NOT_FOUND){ settings_=NodeSettings{}; missing|=settings_dirty; }
        else if(err!=ESP_OK) return err;
        err=load_contacts();
        if(err==ESP_ERR_NOT_FOUND){ status_.contact_count=0; missing|=contacts_dirty; }
        else if(err!=ESP_OK) return err;
        err=load_channels();
        if(err==ESP_ERR_NOT_FOUND){
            constexpr uint8_t public_psk[]={0x8b,0x33,0x87,0xe9,0xc5,0xcd,0xea,0x6a,0xc9,0xe5,0xed,0xba,0xa1,0x15,0xcd,0x72};
            SecretChannel c; std::strcpy(c.value.name,"Public");
            std::memcpy(c.value.secret,public_psk,sizeof(public_psk)); c.value.key_length=16;
            if(!dataset_->write_channel(0,&c.value)) return ESP_ERR_INVALID_STATE;
            recount_channels(); missing|=channels_dirty;
        }else if(err!=ESP_OK) return err;
        return ESP_OK;
    }
    esp_err_t Store::load_settings(){
        File f(settings_path,false);
        if(f.error()!=ESP_OK) return f.error();
        NodeSettings next{}; ScopeConfig scope{};
        struct WipeScope {ScopeConfig &s;~WipeScope(){meshcore_port::crypto::wipe(&s,sizeof(s));}} wipe_scope{scope}; uint8_t tx=0,flags=0,version=0;
        if(!f.u8(version))return f.error();
        if(version<format_version || version>settings_version)return ESP_ERR_NOT_SUPPORTED;
        if(!f.bytes(next.node_name,32) || !f.u32(next.radio.frequency_hz) || !f.u32(next.radio.bandwidth_hz) ||
            !f.u8(next.radio.spreading_factor) || !f.u8(next.radio.coding_rate) || !f.u8(tx) || !f.u8(flags)) return f.error();
        std::memcpy(&next.radio.tx_power_dbm,&tx,1);
        next.cad_enabled=flags&1; next.repeating=flags&2; next.share_position=flags&4;
        if(flags&~7)return ESP_ERR_INVALID_ARG;
        if(version>=previous_settings_version){
            uint8_t position_flags=0;
            if(!f.u8(position_flags)||!f.i32(next.latitude_e6)||!f.i32(next.longitude_e6)||
                !f.u32(next.rx_delay_milli)||!f.u32(next.airtime_factor_milli)||
                !f.u8(next.manual_add_contacts)||!f.u8(next.telemetry_modes)||!f.u8(next.multi_acks)||
                !f.u8(next.autoadd_config)||!f.u8(next.autoadd_max_hops)||!f.u8(next.path_hash_mode)||
                !f.bytes(scope.name,sizeof(scope.name))||!f.bytes(scope.key,sizeof(scope.key)))return f.error();
            if((position_flags&~3)||!std::memchr(scope.name,0,sizeof(scope.name)))return ESP_ERR_INVALID_ARG;
            next.gps_source=position_flags&1;next.manual_position_valid=position_flags&2;
            if(!scope.name[0])scope=ScopeConfig{};
        }
        if(version>=retention_settings_version && !f.u32(next.message_retention_seconds))return f.error();
        if(version>=gps_settings_version){
            uint8_t enabled=0;
            if(!f.u8(enabled)||!f.u32(next.gps_interval_seconds))return f.error();
            if(enabled>1)return ESP_ERR_INVALID_ARG;
            next.gps_enabled=enabled!=0;
        }
        if(version>=repeater_settings_version && (!f.u32(next.repeater_retention_seconds)||!f.u32(next.repeater_cleanup_interval_seconds)))return f.error();
        if(version>=timeout_settings_version && !f.u32(next.gps_timeout_seconds))return f.error();
        if(version>=settings_version){
            uint8_t on_demand=0;
            if(!f.u8(on_demand))return f.error();
            if(on_demand>1)return ESP_ERR_INVALID_ARG;
            next.gps_on_demand=on_demand!=0;
        }
        if(!valid_settings(next))return ESP_ERR_INVALID_ARG;
        const auto err=f.finish();
        if(err==ESP_OK){ normalize_name(next.node_name); settings_=next;scope_=scope; }
        return err;
    }
    esp_err_t Store::load_contacts(){
        File f(contacts_path,false); if(f.error()!=ESP_OK) return f.error();
        uint16_t count=0;
        if(!f.header() || !f.u16(count)) return f.error();
        if(count>max_contacts) return ESP_ERR_INVALID_SIZE;
        for(size_t i=0;i<count;++i){
            ContactRecord c{};
            if(!read_contact(f,c)) return f.error();
            if(!valid_contact(c) || find_contact(c.public_key)!=max_contacts) return ESP_ERR_INVALID_ARG;
            normalize_contact(c);
            if(!dataset_->write_contact(c)) return ESP_ERR_INVALID_STATE;
            status_.contact_count=dataset_->contact_count();
        }
        return f.finish();
    }
    esp_err_t Store::load_channels(){
        File f(channels_path,false); if(f.error()!=ESP_OK) return f.error();
        uint8_t slots=0;
        if(!f.header() || !f.u8(slots)) return f.error();
        if(slots>max_channels) return ESP_ERR_INVALID_SIZE;
        for(size_t i=0;i<slots;++i){
            uint8_t used=0; if(!f.u8(used)) return f.error();
            if(used>1) return ESP_ERR_INVALID_ARG;
            if(!used) continue;
            SecretChannel holder; auto &c=holder.value;
            if(!f.bytes(c.name,32) || !f.u8(c.key_length) || !f.bytes(c.secret,32)) return f.error();
            if(!channel_valid(c)) return ESP_ERR_INVALID_ARG;
            normalize_name(c.name);
            if(!dataset_->write_channel(i,&c)) return ESP_ERR_INVALID_STATE;
        }
        const auto err=f.finish(); if(err==ESP_OK) recount_channels(); return err;
    }
    esp_err_t Store::save_settings() const {
        File f(settings_path,true);
        const uint8_t flags=(settings_.cad_enabled?1:0)|(settings_.repeating?2:0)|(settings_.share_position?4:0);
        (void)(f.p8(settings_version) && f.put(settings_.node_name,32) && f.p32(settings_.radio.frequency_hz) &&
            f.p32(settings_.radio.bandwidth_hz) && f.p8(settings_.radio.spreading_factor) && f.p8(settings_.radio.coding_rate) &&
            f.p8(uint8_t(settings_.radio.tx_power_dbm)) && f.p8(flags) &&
            f.p8((settings_.gps_source?1:0)|(settings_.manual_position_valid?2:0)) &&
            f.p32(uint32_t(settings_.latitude_e6)) && f.p32(uint32_t(settings_.longitude_e6)) &&
            f.p32(settings_.rx_delay_milli) && f.p32(settings_.airtime_factor_milli) &&
            f.p8(settings_.manual_add_contacts) && f.p8(settings_.telemetry_modes) && f.p8(settings_.multi_acks) &&
            f.p8(settings_.autoadd_config) && f.p8(settings_.autoadd_max_hops) && f.p8(settings_.path_hash_mode) &&
            f.put(scope_.name,sizeof(scope_.name)) && f.put(scope_.key,sizeof(scope_.key)) && f.p32(settings_.message_retention_seconds) &&
            f.p8(settings_.gps_enabled?1:0) && f.p32(settings_.gps_interval_seconds) &&
            f.p32(settings_.repeater_retention_seconds) && f.p32(settings_.repeater_cleanup_interval_seconds) &&
            f.p32(settings_.gps_timeout_seconds) && f.p8(settings_.gps_on_demand?1:0));
        return f.finish();
    }
    esp_err_t Store::save_contacts() const {
        if(dataset_->contact_count()!=status_.contact_count) return ESP_ERR_INVALID_STATE;
        File f(contacts_path,true);
        if(f.p8(format_version) && f.p16(uint16_t(status_.contact_count))){
            for(size_t i=0;i<status_.contact_count;++i){
                ContactRecord c{};
                if(!dataset_->read_contact(i,c) || !valid_contact(c)) return ESP_ERR_INVALID_STATE;
                normalize_contact(c);
                if(!write_contact(f,c)) break;
            }
        }
        return f.finish();
    }
    esp_err_t Store::save_channels() const {
        File f(channels_path,true);
        if(f.p8(format_version) && f.p8(uint8_t(max_channels))){
            for(size_t i=0;i<max_channels;++i){
                SecretChannel holder; const bool used=dataset_->read_channel(i,holder.value); const auto &c=holder.value;
                if(!f.p8(used?1:0)) break;
                if(used && !(f.put(c.name,32) && f.p8(c.key_length) && f.put(c.secret,32))) break;
            }
        }
        return f.finish();
    }
    esp_err_t Store::set_scope(const ScopeConfig &value,int64_t now){
        if(!status_.loaded)return ESP_ERR_INVALID_STATE;
        const auto *end=static_cast<const char*>(std::memchr(value.name,0,sizeof(value.name)));
        if(!end)return ESP_ERR_INVALID_ARG;
        ScopeConfig next{};
        struct WipeScope {ScopeConfig &s;~WipeScope(){meshcore_port::crypto::wipe(&s,sizeof(s));}} wipe_next{next};
        if(value.name[0]){
            std::memcpy(next.name,value.name,size_t(end-value.name));
            std::memcpy(next.key,value.key,sizeof(next.key));
        }
        if(std::memcmp(next.name,scope_.name,sizeof(next.name))==0 && std::memcmp(next.key,scope_.key,sizeof(next.key))==0)return ESP_OK;
        scope_=next;++status_.settings_revision;mark(settings_dirty,now);return ESP_OK;
    }
    esp_err_t Store::set_settings(const NodeSettings &value,int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(!valid_settings(value)) return ESP_ERR_INVALID_ARG;
        if(same_settings(settings_,value)) return ESP_OK;
        settings_=value; normalize_name(settings_.node_name); ++status_.settings_revision; mark(settings_dirty,now); return ESP_OK;
    }
    size_t Store::find_contact(const uint8_t key[32]) const {
        ContactRecord c{};
        for(size_t i=0;i<dataset_->contact_count();++i)
            if(dataset_->read_contact(i,c) && std::memcmp(c.public_key,key,32)==0) return i;
        return max_contacts;
    }
    void Store::contacts_changed(int64_t now){
        if(!status_.loaded) return;
        status_.contact_count=dataset_->contact_count(); ++status_.contact_revision; mark(contacts_dirty,now);
    }
    esp_err_t Store::upsert_contact(const ContactRecord &value,int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(!valid_contact(value)) return ESP_ERR_INVALID_ARG;
        ContactRecord next=value; normalize_contact(next);
        const auto index=find_contact(next.public_key);
        if(index==max_contacts && status_.contact_count==max_contacts) return ESP_ERR_NO_MEM;
        ContactRecord old{};
        if(index!=max_contacts && dataset_->read_contact(index,old) && same_contact(old,next)) return ESP_OK;
        if(!dataset_->write_contact(next)) return ESP_ERR_INVALID_STATE;
        contacts_changed(now); return ESP_OK;
    }
    esp_err_t Store::delete_contact(const uint8_t key[32],int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(!key) return ESP_ERR_INVALID_ARG;
        if(!dataset_->erase_contact(key)) return ESP_ERR_NOT_FOUND;
        contacts_changed(now); return ESP_OK;
    }
    bool Store::contact_at(size_t index,ContactRecord &out) const {
        return status_.loaded && index<status_.contact_count && dataset_->read_contact(index,out);
    }
    void Store::recount_channels(){
        status_.channel_count=0;
        for(size_t i=0;i<max_channels;++i){ SecretChannel c; if(dataset_->read_channel(i,c.value)) ++status_.channel_count; }
    }
    esp_err_t Store::set_channel(size_t index,const ChannelConfig &value,int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(index>=max_channels || !channel_valid(value)) return ESP_ERR_INVALID_ARG;
        SecretChannel old,next; next.value=value; normalize_name(next.value.name);
        if(dataset_->read_channel(index,old.value) && std::strcmp(old.value.name,value.name)==0 && old.value.key_length==value.key_length &&
            std::memcmp(old.value.secret,value.secret,32)==0) return ESP_OK;
        if(!dataset_->write_channel(index,&next.value)) return ESP_ERR_INVALID_STATE;
        recount_channels(); ++status_.channel_revision; mark(channels_dirty,now); return ESP_OK;
    }
    esp_err_t Store::delete_channel(size_t index,int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(index>=max_channels) return ESP_ERR_INVALID_ARG;
        SecretChannel old;
        if(!dataset_->read_channel(index,old.value)) return ESP_ERR_NOT_FOUND;
        if(!dataset_->write_channel(index,nullptr)) return ESP_ERR_INVALID_STATE;
        recount_channels(); ++status_.channel_revision; mark(channels_dirty,now); return ESP_OK;
    }
    bool Store::channel_at(size_t index,ChannelConfig &out) const {
        return status_.loaded && index<max_channels && dataset_->read_channel(index,out);
    }
    bool Store::channel_info(size_t index,ChannelInfo &out) const {
        if(!status_.loaded || index>=max_channels) return false;
        SecretChannel c; out={}; out.used=dataset_->read_channel(index,c.value);
        if(out.used) std::memcpy(out.name,c.value.name,32);
        return true;
    }
}
