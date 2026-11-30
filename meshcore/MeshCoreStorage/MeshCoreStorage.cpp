#include "MeshCoreStorage.h"
#include "RadioAdapter.h"
#include "SD.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#include <limits>

namespace meshcore::storage {
    namespace {
        constexpr char tag[] = "MeshStorage", consumer[] = "MeshCoreStorage";
        constexpr char directory[] = "/sdcard/meshCore";
        constexpr char settings_path[] = "/sdcard/meshCore/settings.bin";
        constexpr char contacts_path[] = "/sdcard/meshCore/contacts.bin";
        constexpr char channels_path[] = "/sdcard/meshCore/channels.bin";
        constexpr uint8_t format_version = 1, settings_version = 2;
        constexpr int64_t interval_us = int64_t(storage_config::write_interval_seconds) * 1000000;
        constexpr size_t max_contacts = storage_config::max_contacts, max_channels = storage_config::max_channels;
        static_assert(max_contacts <= 65535 && max_channels <= 255);
        int64_t next_deadline(int64_t now){
            return now > std::numeric_limits<int64_t>::max() - interval_us ? std::numeric_limits<int64_t>::max() : now + interval_us;
        }
        bool text_valid(const char (&name)[32]){ return name[0] != 0 && std::memchr(name, 0, sizeof(name)); }
        bool nonzero(const uint8_t *bytes, size_t count){
            for(size_t i=0; i<count; ++i) if(bytes[i]) return true;
            return false;
        }
        bool contact_valid(const ContactRecord &c){
            const unsigned hash_size = (c.out_path_len >> 6) + 1, count = c.out_path_len & 63;
            return std::memchr(c.name,0,sizeof(c.name)) && nonzero(c.public_key, sizeof(c.public_key)) && c.type >= 1 && c.type <= 4 &&
                (c.out_path_len == 0xff || (hash_size <= 3 && hash_size * count <= sizeof(c.out_path)));
        }
        bool channel_valid(const ChannelConfig &c){
            return text_valid(c.name) && (c.key_length == 16 || c.key_length == 32) && nonzero(c.secret, c.key_length) &&
                (c.key_length == 32 ? nonzero(c.secret+16,16) : !nonzero(c.secret+16,16));
        }
        bool same_radio(const RadioConfig &a, const RadioConfig &b){
            return a.frequency_hz == b.frequency_hz && a.bandwidth_hz == b.bandwidth_hz &&
                a.spreading_factor == b.spreading_factor && a.coding_rate == b.coding_rate && a.tx_power_dbm == b.tx_power_dbm;
        }
        bool same_settings(const NodeSettings &a, const NodeSettings &b){
            return std::strcmp(a.node_name,b.node_name)==0 && same_radio(a.radio,b.radio) && a.cad_enabled==b.cad_enabled &&
                a.repeating==b.repeating && a.share_position==b.share_position &&
                a.gps_source==b.gps_source && a.manual_position_valid==b.manual_position_valid &&
                a.latitude_e6==b.latitude_e6 && a.longitude_e6==b.longitude_e6 &&
                a.rx_delay_milli==b.rx_delay_milli && a.airtime_factor_milli==b.airtime_factor_milli &&
                a.manual_add_contacts==b.manual_add_contacts && a.telemetry_modes==b.telemetry_modes &&
                a.multi_acks==b.multi_acks && a.autoadd_config==b.autoadd_config &&
                a.autoadd_max_hops==b.autoadd_max_hops && a.path_hash_mode==b.path_hash_mode;
        }
        bool same_contact(const ContactRecord &a, const ContactRecord &b){
            return std::memcmp(a.public_key,b.public_key,32)==0 && std::strcmp(a.name,b.name)==0 && a.type==b.type &&
                a.flags==b.flags && a.out_path_len==b.out_path_len && std::memcmp(a.out_path,b.out_path,64)==0 &&
                a.last_advert_timestamp==b.last_advert_timestamp && a.lastmod==b.lastmod && a.gps_lat==b.gps_lat &&
                a.gps_lon==b.gps_lon && a.sync_since==b.sync_since;
        }
        // Clear unused string/path bytes before persistence; never serialize ABI padding.
        void normalize_name(char (&name)[32]){ const size_t n=std::strlen(name); std::memset(name+n,0,sizeof(name)-n); }
        void normalize_contact(ContactRecord &c){
            normalize_name(c.name);
            const size_t n = c.out_path_len==0xff ? 0 : size_t((c.out_path_len>>6)+1)*(c.out_path_len&63);
            std::memset(c.out_path+n,0,sizeof(c.out_path)-n);
        }
        class File {
        public:
            File(const char *path, bool write): writing_(write){
                handle_=std::fopen(path,write?"wb":"rb");
                if(!handle_) error_=!write && errno==ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
            }
            ~File(){ if(handle_) std::fclose(handle_); }
            File(const File &)=delete;
            File &operator=(const File &)=delete;
            esp_err_t error() const { return error_; }
            bool bytes(void *p,size_t n){
                if(error_!=ESP_OK) return false;
                if(std::fread(p,1,n,handle_)!=n) error_=std::ferror(handle_)?ESP_FAIL:ESP_ERR_INVALID_SIZE;
                return error_==ESP_OK;
            }
            bool put(const void *p,size_t n){
                if(error_!=ESP_OK) return false;
                if(std::fwrite(p,1,n,handle_)!=n) error_=ESP_FAIL;
                return error_==ESP_OK;
            }
            bool u8(uint8_t &v){ return bytes(&v,1); }
            bool u16(uint16_t &v){ uint8_t b[2]{}; if(!bytes(b,2)) return false; v=uint16_t(b[0])|(uint16_t(b[1])<<8); return true; }
            bool u32(uint32_t &v){ uint8_t b[4]{}; if(!bytes(b,4)) return false; v=uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16)|(uint32_t(b[3])<<24); return true; }
            bool i32(int32_t &v){ uint32_t raw=0; if(!u32(raw)) return false; std::memcpy(&v,&raw,4); return true; }
            bool p8(uint8_t v){ return put(&v,1); }
            bool p16(uint16_t v){ const uint8_t b[]={uint8_t(v),uint8_t(v>>8)}; return put(b,2); }
            bool p32(uint32_t v){ const uint8_t b[]={uint8_t(v),uint8_t(v>>8),uint8_t(v>>16),uint8_t(v>>24)}; return put(b,4); }
            bool header(){ uint8_t version=0; if(!u8(version)) return false; if(version!=format_version) error_=ESP_ERR_NOT_SUPPORTED; return error_==ESP_OK; }
            esp_err_t finish(){
                if(!handle_) return error_;
                if(error_==ESP_OK && writing_){
                    if(std::fflush(handle_)!=0 || fsync(fileno(handle_))!=0) error_=ESP_FAIL;
                }else if(error_==ESP_OK){
                    // Basic format/bounds check only, no checksum or recovery.
                    if(std::fgetc(handle_)!=EOF) error_=ESP_ERR_INVALID_SIZE;
                    else if(std::ferror(handle_)) error_=ESP_FAIL;
                }
                if(std::fclose(handle_)!=0 && error_==ESP_OK) error_=ESP_FAIL;
                handle_=nullptr;
                return error_;
            }
        private:
            FILE *handle_=nullptr;
            esp_err_t error_=ESP_OK;
            bool writing_;
        };
        esp_err_t ensure_directory(){
            if(mkdir(directory,0777)==0) return ESP_OK;
            if(errno!=EEXIST) return ESP_FAIL;
            struct stat st{};
            return stat(directory,&st)==0 && S_ISDIR(st.st_mode)?ESP_OK:ESP_FAIL;
        }
        bool read_contact(File &f,ContactRecord &c){
            return f.bytes(c.public_key,32) && f.bytes(c.name,32) && f.u8(c.type) && f.u8(c.flags) && f.u8(c.out_path_len) &&
                f.bytes(c.out_path,64) && f.u32(c.last_advert_timestamp) && f.u32(c.lastmod) && f.i32(c.gps_lat) &&
                f.i32(c.gps_lon) && f.u32(c.sync_since);
        }
        bool write_contact(File &f,const ContactRecord &c){
            return f.put(c.public_key,32) && f.put(c.name,32) && f.p8(c.type) && f.p8(c.flags) && f.p8(c.out_path_len) &&
                f.put(c.out_path,64) && f.p32(c.last_advert_timestamp) && f.p32(c.lastmod) && f.p32(uint32_t(c.gps_lat)) &&
                f.p32(uint32_t(c.gps_lon)) && f.p32(c.sync_since);
        }
    }
    bool Store::valid_settings(const NodeSettings &v){
        return text_valid(v.node_name) && RadioAdapter::valid_config(v.radio) &&
            v.latitude_e6>=-90000000 && v.latitude_e6<=90000000 &&
            v.longitude_e6>=-180000000 && v.longitude_e6<=180000000 &&
            v.manual_add_contacts<=1 && !(v.telemetry_modes&0xc0) &&
            (v.telemetry_modes&3)<=2 && ((v.telemetry_modes>>2)&3)<=2 && ((v.telemetry_modes>>4)&3)<=2 &&
            !(v.autoadd_config&~0x1f) && v.autoadd_max_hops<=64 && v.path_hash_mode<=2;
    }
    esp_err_t Store::set_scope(const ScopeConfig &value,int64_t now){
        if(!status_.loaded)return ESP_ERR_INVALID_STATE;
        const auto *end=static_cast<const char*>(std::memchr(value.name,0,sizeof(value.name)));
        if(!end)return ESP_ERR_INVALID_ARG;
        ScopeConfig next{};
        if(value.name[0]){
            std::memcpy(next.name,value.name,size_t(end-value.name));
            std::memcpy(next.key,value.key,sizeof(next.key));
        }
        if(std::memcmp(next.name,scope_.name,sizeof(next.name))==0 && std::memcmp(next.key,scope_.key,sizeof(next.key))==0)return ESP_OK;
        scope_=next;++status_.settings_revision;mark(settings_dirty,now);return ESP_OK;
    }
    void Store::mark(uint8_t files,int64_t now){
        status_.dirty_files |= files;
        if(status_.next_write_us<0) status_.next_write_us=next_deadline(now);
    }
    esp_err_t Store::request_sd(){
        if(request_held_) return ESP_OK;
        const auto err=hardware::sd::request(consumer);
        if(err==ESP_OK) request_held_=true;
        return err;
    }
    void Store::release_sd(int64_t now){
        if(!request_held_) return;
        const auto err=hardware::sd::release(consumer);
        status_.cleanup_error=err;
        // SD release timeout retains the request; cleanup failures after unmount
        // consume it. Never take a second named request if the first is retained.
        request_held_=err!=ESP_OK && hardware::sd::has_request(consumer);
        status_.release_pending=request_held_;
        if(request_held_ && status_.next_write_us<0) status_.next_write_us=next_deadline(now);
        if(err!=ESP_OK) ESP_LOGW(tag,"SD release failed: %s",esp_err_to_name(err));
    }
    esp_err_t Store::load(int64_t now){
        if(status_.loaded) return ESP_ERR_INVALID_STATE;
        settings_=NodeSettings{}; scope_=ScopeConfig{}; status_.contact_count=0; status_.channel_count=0;
        for(auto &c:channels_) c=ChannelSlot{};
        uint8_t missing=0;
        auto err=request_sd();
        if(err==ESP_OK){
            {
                hardware::sd::Session session(consumer);
                err=session.error();
                if(session.ok()){
                    hardware::sd::CardInfo info{};
                    err=hardware::sd::get_card_info(info);
                    if(err==ESP_OK) err=ensure_directory();
                    if(err==ESP_OK) err=load_files(missing);
                    if(err==ESP_OK){ status_.card_serial=info.serial; status_.card_known=true; update_space(); }
                }
            }
            release_sd(now);
        }
        status_.last_error=err;
        if(err!=ESP_OK){
            status_.contact_count=0; status_.channel_count=0;
            ESP_LOGW(tag,"SD dataset not loaded: %s; explicit reload required",esp_err_to_name(err));
            return err;
        }
        status_.loaded=true;
        ++status_.contact_revision; ++status_.channel_revision; ++status_.settings_revision;
        if(missing) mark(missing,now);
        ESP_LOGI(tag,"SD dataset loaded: contacts=%u channels=%u dirty=0x%02x",unsigned(status_.contact_count),unsigned(status_.channel_count),unsigned(status_.dirty_files));
        return ESP_OK;
    }
    esp_err_t Store::load_files(uint8_t &missing){
        auto err=load_settings();
        if(err==ESP_ERR_NOT_FOUND){ settings_=NodeSettings{}; missing|=settings_dirty; }
        else if(err!=ESP_OK) return err;
        err=load_contacts();
        if(err==ESP_ERR_NOT_FOUND){ status_.contact_count=0; missing|=contacts_dirty; }
        else if(err!=ESP_OK) return err;
        err=load_channels();
        if(err==ESP_ERR_NOT_FOUND){
            // Same preconfigured Public group as pinned upstream MyMesh.cpp.
            constexpr uint8_t public_psk[]={0x8b,0x33,0x87,0xe9,0xc5,0xcd,0xea,0x6a,0xc9,0xe5,0xed,0xba,0xa1,0x15,0xcd,0x72};
            auto &slot=channels_[0]; slot.used=true; std::strcpy(slot.config.name,"Public");
            std::memcpy(slot.config.secret,public_psk,sizeof(public_psk)); slot.config.key_length=16;
            recount_channels(); missing|=channels_dirty;
        }else if(err!=ESP_OK) return err;
        return ESP_OK;
    }
    esp_err_t Store::load_settings(){
        File f(settings_path,false);
        if(f.error()!=ESP_OK) return f.error();
        NodeSettings next{}; ScopeConfig scope{}; uint8_t tx=0,flags=0,version=0;
        if(!f.u8(version))return f.error();
        if(version!=format_version && version!=settings_version)return ESP_ERR_NOT_SUPPORTED;
        if(!f.bytes(next.node_name,32) || !f.u32(next.radio.frequency_hz) || !f.u32(next.radio.bandwidth_hz) ||
            !f.u8(next.radio.spreading_factor) || !f.u8(next.radio.coding_rate) || !f.u8(tx) || !f.u8(flags)) return f.error();
        std::memcpy(&next.radio.tx_power_dbm,&tx,1);
        next.cad_enabled=flags&1; next.repeating=flags&2; next.share_position=flags&4;
        if(flags&~7)return ESP_ERR_INVALID_ARG;
        if(version==settings_version){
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
            if(!contact_valid(c) || find_contact(c.public_key)!=max_contacts) return ESP_ERR_INVALID_ARG;
            normalize_contact(c); contacts_[status_.contact_count++]=c;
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
            auto &c=channels_[i].config;
            if(!f.bytes(c.name,32) || !f.u8(c.key_length) || !f.bytes(c.secret,32)) return f.error();
            if(!channel_valid(c)) return ESP_ERR_INVALID_ARG;
            normalize_name(c.name); channels_[i].used=true;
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
            f.put(scope_.name,sizeof(scope_.name)) && f.put(scope_.key,sizeof(scope_.key)));
        return f.finish();
    }
    esp_err_t Store::save_contacts() const {
        File f(contacts_path,true);
        if(f.p8(format_version) && f.p16(uint16_t(status_.contact_count))){
            for(size_t i=0;i<status_.contact_count;++i) if(!write_contact(f,contacts_[i])) break;
        }
        return f.finish();
    }
    esp_err_t Store::save_channels() const {
        File f(channels_path,true);
        if(f.p8(format_version) && f.p8(uint8_t(max_channels))){
            for(const auto &slot:channels_){
                if(!f.p8(slot.used?1:0)) break;
                if(slot.used && !(f.put(slot.config.name,32) && f.p8(slot.config.key_length) && f.put(slot.config.secret,32))) break;
            }
        }
        return f.finish();
    }
    void Store::service(int64_t now){
        if(status_.next_write_us<0 || now<status_.next_write_us) return;
        status_.next_write_us=-1;
        if(!status_.loaded || !status_.dirty_files){ release_sd(now); return; }
        ++status_.batches_attempted;
        auto err=request_sd();
        if(err==ESP_OK){
            {
                hardware::sd::Session session(consumer);
                err=session.error();
                if(session.ok()){
                    hardware::sd::CardInfo info{}; err=hardware::sd::get_card_info(info);
                    // Best-effort card replacement guard, not a cryptographic identity.
                    if(err==ESP_OK && (!status_.card_known || info.serial!=status_.card_serial)) err=ESP_ERR_INVALID_STATE;
                    if(err==ESP_OK){
                        auto save=[&](uint8_t bit,esp_err_t (Store::*method)() const){
                            if(!(status_.dirty_files&bit)) return;
                            const auto result=(this->*method)();
                            if(result==ESP_OK) status_.dirty_files &= uint8_t(~bit);
                            else if(err==ESP_OK) err=result;
                        };
                        save(settings_dirty,&Store::save_settings);
                        save(contacts_dirty,&Store::save_contacts);
                        save(channels_dirty,&Store::save_channels);
                        update_space();
                    }
                }
            }
            release_sd(esp_timer_get_time());
        }
        status_.last_error=err;
        if(err==ESP_OK && status_.cleanup_error==ESP_OK){ ++status_.batches_succeeded; ESP_LOGI(tag,"Batch saved; dirty=0x%02x",unsigned(status_.dirty_files)); }
        else ESP_LOGW(tag,"Batch incomplete: io=%s cleanup=%s dirty=0x%02x",esp_err_to_name(err),esp_err_to_name(status_.cleanup_error),unsigned(status_.dirty_files));
        if(status_.dirty_files || request_held_) status_.next_write_us=next_deadline(esp_timer_get_time());
        else status_.next_write_us=-1;
    }
    esp_err_t Store::set_settings(const NodeSettings &value,int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(!valid_settings(value)) return ESP_ERR_INVALID_ARG;
        if(same_settings(settings_,value)) return ESP_OK;
        settings_=value; normalize_name(settings_.node_name); ++status_.settings_revision; mark(settings_dirty,now); return ESP_OK;
    }
    size_t Store::find_contact(const uint8_t key[32]) const {
        for(size_t i=0;i<status_.contact_count;++i) if(std::memcmp(contacts_[i].public_key,key,32)==0) return i;
        return max_contacts;
    }
    esp_err_t Store::upsert_contact(const ContactRecord &value,int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(!contact_valid(value)) return ESP_ERR_INVALID_ARG;
        ContactRecord next=value; normalize_contact(next);
        size_t index=find_contact(next.public_key);
        if(index==max_contacts){
            if(status_.contact_count==max_contacts) return ESP_ERR_NO_MEM;
            index=status_.contact_count++;
        }else if(same_contact(contacts_[index],next)) return ESP_OK;
        contacts_[index]=next; ++status_.contact_revision; mark(contacts_dirty,now); return ESP_OK;
    }
    esp_err_t Store::delete_contact(const uint8_t key[32],int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(!key) return ESP_ERR_INVALID_ARG;
        const auto index=find_contact(key); if(index==max_contacts) return ESP_ERR_NOT_FOUND;
        // Dense list; revision protects readers from index movement.
        if(index+1<status_.contact_count) contacts_[index]=contacts_[status_.contact_count-1];
        contacts_[--status_.contact_count]=ContactRecord{};
        ++status_.contact_revision; mark(contacts_dirty,now); return ESP_OK;
    }
    bool Store::contact_at(size_t index,ContactRecord &out) const {
        if(!status_.loaded || index>=status_.contact_count) return false;
        out=contacts_[index]; return true;
    }
    void Store::update_space(){
        uint64_t total=0,free=0;
        status_.storage_space_valid=esp_vfs_fat_info(hardware::sd::mount_point,&total,&free)==ESP_OK && free<=total;
        if(status_.storage_space_valid){
            status_.storage_total_kib=uint32_t(std::min<uint64_t>(total/1024,UINT32_MAX));
            status_.storage_used_kib=uint32_t(std::min<uint64_t>((total-free)/1024,UINT32_MAX));
        }
    }
    void Store::recount_channels(){ status_.channel_count=0; for(const auto &slot:channels_) if(slot.used) ++status_.channel_count; }
    esp_err_t Store::set_channel(size_t index,const ChannelConfig &value,int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(index>=max_channels || !channel_valid(value)) return ESP_ERR_INVALID_ARG;
        auto &slot=channels_[index];
        if(slot.used && std::strcmp(slot.config.name,value.name)==0 && slot.config.key_length==value.key_length &&
            std::memcmp(slot.config.secret,value.secret,32)==0) return ESP_OK;
        slot.used=true; slot.config=value; normalize_name(slot.config.name); recount_channels();
        ++status_.channel_revision; mark(channels_dirty,now); return ESP_OK;
    }
    esp_err_t Store::delete_channel(size_t index,int64_t now){
        if(!status_.loaded) return ESP_ERR_INVALID_STATE;
        if(index>=max_channels) return ESP_ERR_INVALID_ARG;
        if(!channels_[index].used) return ESP_ERR_NOT_FOUND;
        channels_[index]=ChannelSlot{}; recount_channels(); ++status_.channel_revision; mark(channels_dirty,now); return ESP_OK;
    }
    bool Store::channel_at(size_t index,ChannelConfig &out) const {
        if(!status_.loaded || index>=max_channels || !channels_[index].used) return false;
        out=channels_[index].config; return true;
    }
    bool Store::channel_info(size_t index,ChannelInfo &out) const {
        if(!status_.loaded || index>=max_channels) return false;
        out={}; out.used=channels_[index].used;
        if(out.used) std::memcpy(out.name,channels_[index].config.name,32);
        return true;
    }
}
