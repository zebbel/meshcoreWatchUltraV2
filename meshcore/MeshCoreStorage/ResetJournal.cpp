#include "ResetJournal.h"
#include "NVS.h"
namespace meshcore::storage {
namespace {constexpr char ns[]="meshcore",key[]="reset_pending";}
esp_err_t read_reset_journal(ResetJournal &j,bool &pending){
    using namespace hardware::nvs;Handle h;pending=false;uint8_t raw[reset_journal_size]{};size_t n=sizeof(raw);
    auto e=open(ns,Access::read_only,h);if(e==ESP_OK)e=read_blob(h,key,raw,&n);close(h);
    if(is_not_found(e))return ESP_OK;
    if(e!=ESP_OK)return e;
    if(!decode_reset_journal(raw,n,j))return ESP_ERR_INVALID_RESPONSE;
    pending=true;return ESP_OK;
}
esp_err_t begin_reset(const ResetJournal &j){
    using namespace hardware::nvs;Handle h;uint8_t raw[reset_journal_size]{};
    if(!encode_reset_journal(j,raw,sizeof(raw)))return ESP_ERR_INVALID_ARG;
    auto e=open(ns,Access::read_write,h);if(e==ESP_OK)e=write_blob(h,key,raw,sizeof(raw));if(e==ESP_OK)e=commit(h);close(h);return e;
}
esp_err_t finish_reset(){
    using namespace hardware::nvs;Handle h;auto e=open(ns,Access::read_write,h);
    if(e==ESP_OK){e=erase(h,key);if(is_not_found(e))e=ESP_OK;if(e==ESP_OK)e=commit(h);}
    close(h);return e;
}
}
