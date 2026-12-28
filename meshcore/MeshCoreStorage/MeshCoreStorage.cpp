#include "StorageCodec.h"
#include "SD.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include <algorithm>
namespace meshcore::storage {
    using namespace internal;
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
        request_held_=err!=ESP_OK && hardware::sd::has_request(consumer);
        status_.release_pending=request_held_;
        if(request_held_ && status_.next_write_us<0) status_.next_write_us=next_deadline(now);
        if(err!=ESP_OK) ESP_LOGW(tag,"SD release failed: %s",esp_err_to_name(err));
    }
    esp_err_t Store::load(int64_t now){
        if(status_.loaded || !dataset_ || !dataset_->reset_dataset()) return ESP_ERR_INVALID_STATE;
        settings_=NodeSettings{}; scope_=ScopeConfig{}; status_.contact_count=0; status_.channel_count=0;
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
        if(err==ESP_OK && status_.cleanup_error!=ESP_OK)err=status_.cleanup_error;
        status_.last_error=err;
        if(err!=ESP_OK){
            (void)dataset_->reset_dataset();
            status_.contact_count=0; status_.channel_count=0;status_.card_known=false;
            ESP_LOGW(tag,"SD dataset not loaded: %s; explicit reload required",esp_err_to_name(err));
            return err;
        }
        status_.loaded=true;
        ++status_.contact_revision; ++status_.channel_revision; ++status_.settings_revision;
        if(missing) mark(missing,now);
        ESP_LOGI(tag,"SD dataset loaded: contacts=%u channels=%u dirty=0x%02x",unsigned(status_.contact_count),unsigned(status_.channel_count),unsigned(status_.dirty_files));
        return ESP_OK;
    }
    esp_err_t Store::flush(int64_t now){
        if(!status_.loaded)return ESP_ERR_INVALID_STATE;
        if(status_.dirty_files||request_held_){status_.next_write_us=now;service(now);}
        if(status_.dirty_files||request_held_)return status_.last_error!=ESP_OK?status_.last_error:status_.cleanup_error!=ESP_OK?status_.cleanup_error:ESP_ERR_INVALID_STATE;
        return status_.cleanup_error;
    }
    esp_err_t Store::verify_card(int64_t now){
        namespace sd=hardware::sd;
        if(!status_.loaded || !status_.card_known || status_.dirty_files) return ESP_ERR_INVALID_STATE;
        // A previous verification may have retained a filesystem request after
        // a timeout. Release it first; do not mount over active raw ownership.
        if(request_held_){
            release_sd(now);
            if(status_.cleanup_error!=ESP_OK) return status_.cleanup_error;
        }
        if(sd::get_state()!=sd::State::off || sd::get_consumer_count()!=0) return ESP_ERR_INVALID_STATE;
        auto err=request_sd();
        if(err!=ESP_OK) return err;
        {
            sd::Session session(consumer);
            err=session.error();
            if(session.ok()){
                sd::CardInfo info{};
                err=sd::get_card_info(info);
                if(err==ESP_OK && info.serial!=status_.card_serial) err=ESP_ERR_INVALID_STATE;
            }
        }
        release_sd(now);
        if(status_.cleanup_error!=ESP_OK) return status_.cleanup_error;
        if(err==ESP_OK && (sd::get_state()!=sd::State::off || sd::get_consumer_count()!=0)) err=ESP_ERR_INVALID_STATE;
        return err;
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
        if(err==ESP_OK && status_.cleanup_error==ESP_OK) ++status_.batches_succeeded;
        else ESP_LOGW(tag,"Batch incomplete: io=%s cleanup=%s dirty=0x%02x",esp_err_to_name(err),esp_err_to_name(status_.cleanup_error),unsigned(status_.dirty_files));
        if(status_.dirty_files || request_held_) status_.next_write_us=next_deadline(esp_timer_get_time());
        else status_.next_write_us=-1;
    }
    void Store::update_space(){
        uint64_t total=0,free=0;
        status_.storage_space_valid=esp_vfs_fat_info(hardware::sd::mount_point,&total,&free)==ESP_OK && free<=total;
        if(status_.storage_space_valid){
            status_.storage_total_kib=uint32_t(std::min<uint64_t>(total/1024,UINT32_MAX));
            status_.storage_used_kib=uint32_t(std::min<uint64_t>((total-free)/1024,UINT32_MAX));
        }
    }
}
