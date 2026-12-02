#include "DevicePreferences.h"
#include "NVS.h"
#include <Identity.h>
#include <cstring>
#include "CryptoSupport.h"
namespace meshcore::storage {
namespace {constexpr char ns[]="meshcore",key[]="deviceprefs";struct Bytes{uint8_t b[device_preferences_size]{};~Bytes(){meshcore_port::crypto::wipe(b,sizeof(b));}};}
esp_err_t load_device_preferences(DevicePreferences &out){
    using namespace hardware::nvs;Handle h;Bytes raw;size_t n=sizeof(raw.b);out={};
    auto e=open(ns,Access::read_only,h);if(e==ESP_OK)e=read_blob(h,key,raw.b,&n);close(h);
    if(is_not_found(e))return ESP_OK;
    if(e!=ESP_OK)return e;
    return decode_device_preferences(raw.b,n,out)?ESP_OK:ESP_ERR_INVALID_RESPONSE;
}
esp_err_t save_device_preferences(const DevicePreferences &v){
    using namespace hardware::nvs;Handle h;Bytes raw;
    if(!encode_device_preferences(v,raw.b,sizeof(raw.b)))return ESP_ERR_INVALID_ARG;
    auto e=open(ns,Access::read_write,h);if(e==ESP_OK)e=write_blob(h,key,raw.b,sizeof(raw.b));if(e==ESP_OK)e=commit(h);close(h);return e;
}
esp_err_t save_imported_identity(const uint8_t *key_bytes){
    if(!key_bytes||!mesh::LocalIdentity::validatePrivateKey(key_bytes))return ESP_ERR_INVALID_ARG;
    struct Secret {mesh::LocalIdentity identity;uint8_t raw[96]{};~Secret(){meshcore_port::crypto::wipe(&identity,sizeof(identity));meshcore_port::crypto::wipe(raw,sizeof(raw));}} secret;
    secret.identity.readFrom(key_bytes,64);
    if(secret.identity.writeTo(secret.raw,sizeof(secret.raw))!=sizeof(secret.raw))return ESP_ERR_INVALID_RESPONSE;
    using namespace hardware::nvs;Handle h;
    auto e=open(ns,Access::read_write,h);
    if(e==ESP_OK)e=write_blob(h,"identity",secret.raw,sizeof(secret.raw));
    if(e==ESP_OK)e=commit(h);
    close(h);return e;
}
}
