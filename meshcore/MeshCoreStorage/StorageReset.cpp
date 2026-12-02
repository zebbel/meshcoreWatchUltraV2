#include "StorageInternal.h"
#include "ResetJournal.h"
#include "SD.h"
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
namespace meshcore::storage {
    using namespace internal;
    // Boot recovery only, before Store::load and before RF/BLE activation.
    static esp_err_t reset_sd(uint32_t expected_serial,bool erase_files){
        constexpr char reset_consumer[]="MeshCoreReset";
        auto e=hardware::sd::request(reset_consumer);
        if(e!=ESP_OK)return e;
        {
            hardware::sd::Session session(reset_consumer);
            e=session.error();
            if(session.ok()){
                hardware::sd::CardInfo info{};
                e=hardware::sd::get_card_info(info);
                if(e==ESP_OK&&info.serial!=expected_serial)e=ESP_ERR_INVALID_STATE;
                if(e==ESP_OK&&erase_files)e=erase_owned_files([](const char *path){
                    struct stat st{};
                    if(stat(path,&st)!=0)return errno==ENOENT?ESP_OK:ESP_FAIL;
                    if(!S_ISREG(st.st_mode))return ESP_ERR_INVALID_STATE;
                    if(unlink(path)!=0)return ESP_FAIL;
                    return ESP_OK;
                },settings_path,contacts_path,channels_path);
            }
        }
        const auto cleanup=hardware::sd::release(reset_consumer);
        return e==ESP_OK?cleanup:e;
    }
    esp_err_t check_reset_sd(uint32_t expected_serial){return reset_sd(expected_serial,false);}
    esp_err_t reset_owned_sd(uint32_t expected_serial){return reset_sd(expected_serial,true);}
}
