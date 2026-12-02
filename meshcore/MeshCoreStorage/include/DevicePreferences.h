#pragma once
#include "esp_err.h"
#include <cstdint>
#include <cstddef>
namespace meshcore::storage {
struct DevicePreferences {uint32_t pin=0;int8_t timezone=0;};
constexpr bool valid_pin(uint32_t v){return v==0||(v>=100000&&v<=999999);}
constexpr bool valid_timezone(int v){return v>=-12&&v<=14;}
constexpr size_t device_preferences_size=6;
inline bool encode_device_preferences(const DevicePreferences &v,uint8_t *out,size_t cap){
    if(!out||cap!=device_preferences_size||!valid_pin(v.pin)||!valid_timezone(v.timezone))return false;
    out[0]=1;for(unsigned i=0;i<4;++i)out[1+i]=uint8_t(v.pin>>(8*i));out[5]=uint8_t(v.timezone);return true;
}
inline bool decode_device_preferences(const uint8_t *raw,size_t n,DevicePreferences &out){
    if(!raw||n!=device_preferences_size||raw[0]!=1)return false;
    DevicePreferences v;for(unsigned i=0;i<4;++i)v.pin|=uint32_t(raw[1+i])<<(8*i);
    const int tz=raw[5]<128?raw[5]:int(raw[5])-256;
    if(!valid_pin(v.pin)||!valid_timezone(tz))return false;
    v.timezone=static_cast<int8_t>(tz);out=v;return true;
}
// NVS record in MeshCore namespace only, no SD schema migration.
esp_err_t load_device_preferences(DevicePreferences &out);
esp_err_t save_imported_identity(const uint8_t private_key[64]);
esp_err_t save_device_preferences(const DevicePreferences &value);
}
