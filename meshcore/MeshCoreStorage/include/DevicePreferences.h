#pragma once
#include "esp_err.h"
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
namespace meshcore::storage {
// Legacy scan response is 31 bytes, including two bytes of AD overhead.
constexpr size_t ble_name_max_bytes=29;
constexpr size_t ble_name_capacity=ble_name_max_bytes+1;
// Exact quarter-hour units avoid floating point and signed-hour truncation in NVS.
struct DevicePreferences {uint32_t pin=0;int8_t timezone_quarters=0;char ble_name[ble_name_capacity]{};};
constexpr bool valid_pin(uint32_t v){return v==0||(v>=100000&&v<=999999);}
constexpr bool valid_timezone_quarters(int v){return v>=-48&&v<=56;}
// Empty means the original generated name. Reject control characters, malformed
// UTF-8, upstream-reserved name characters, and overlength instead of truncating.
inline bool valid_ble_name(const char *name){
    if(!name)return false;
    size_t n=0;while(n<ble_name_capacity&&name[n])++n;
    if(n>=ble_name_capacity)return false;
    bool visible=false;
    for(size_t i=0;i<n;){
        const auto first=static_cast<uint8_t>(name[i]);
        if(first<0x20||first==0x7f||std::strchr("[]\\:,?*",first))return false;
        if(first<0x80){visible|=first!=' ';++i;continue;}
        const size_t width=first>=0xc2&&first<=0xdf?2:first>=0xe0&&first<=0xef?3:first>=0xf0&&first<=0xf4?4:0;
        if(!width||width>n-i)return false;
        for(size_t j=1;j<width;++j)if((static_cast<uint8_t>(name[i+j])&0xc0)!=0x80)return false;
        const auto second=static_cast<uint8_t>(name[i+1]);
        if((first==0xc2&&second<0xa0)||(first==0xe0&&second<0xa0)||(first==0xed&&second>0x9f)||
           (first==0xf0&&second<0x90)||(first==0xf4&&second>0x8f))return false;
        visible=true;i+=width;
    }
    return n==0||visible;
}
inline bool assign_ble_name(char (&out)[ble_name_capacity],const char *name){
    if(!valid_ble_name(name))return false;
    char copy[ble_name_capacity]{};std::memcpy(copy,name,std::strlen(name));
    std::memcpy(out,copy,sizeof(copy));return true;
}
inline bool resolve_ble_name(char (&out)[ble_name_capacity],const char *configured,const uint8_t *public_key){
    if(!valid_ble_name(configured))return false;
    if(configured[0])return assign_ble_name(out,configured);
    if(!public_key)return false;
    std::memset(out,0,sizeof(out));
    const int n=std::snprintf(out,sizeof(out),"MeshCore Watch-%02X%02X%02X",unsigned(public_key[29]),unsigned(public_key[30]),unsigned(public_key[31]));
    return n>0&&size_t(n)<sizeof(out);
}
constexpr size_t legacy_device_preferences_size=6;
constexpr size_t device_preferences_size=6+ble_name_capacity; // v2, 36 bytes
inline bool encode_device_preferences(const DevicePreferences &v,uint8_t *out,size_t cap){
    if(!out||cap!=device_preferences_size||!valid_pin(v.pin)||!valid_timezone_quarters(v.timezone_quarters)||!valid_ble_name(v.ble_name))return false;
    std::memset(out,0,cap);out[0]=2;
    for(unsigned i=0;i<4;++i)out[1+i]=uint8_t(v.pin>>(8*i));
    out[5]=uint8_t(v.timezone_quarters);
    std::memcpy(out+6,v.ble_name,std::strlen(v.ble_name));return true;
}
inline bool decode_device_preferences(const uint8_t *raw,size_t n,DevicePreferences &out){
    if(!raw||(n!=legacy_device_preferences_size&&n!=device_preferences_size))return false;
    const bool legacy=n==legacy_device_preferences_size&&raw[0]==1;
    if(!legacy&&(n!=device_preferences_size||raw[0]!=2))return false;
    DevicePreferences v;for(unsigned i=0;i<4;++i)v.pin|=uint32_t(raw[1+i])<<(8*i);
    const int stored=raw[5]<128?raw[5]:int(raw[5])-256;
    const int tz=legacy?stored*4:stored;
    if(!valid_pin(v.pin)||!valid_timezone_quarters(tz))return false;
    v.timezone_quarters=static_cast<int8_t>(tz);
    if(!legacy){
        std::memcpy(v.ble_name,raw+6,ble_name_capacity);
        if(!valid_ble_name(v.ble_name))return false;
        // Canonical records have a zero-filled tail; do not retain hidden data.
        for(size_t i=std::strlen(v.ble_name);i<ble_name_capacity;++i)if(v.ble_name[i])return false;
    }
    out=v;return true;
}
// Same NVS key; read v1 without writing, encode v2 only on explicit save.
// No SD schema migration, identity or bond changes.
esp_err_t load_device_preferences(DevicePreferences &out);
esp_err_t save_imported_identity(const uint8_t private_key[64]);
esp_err_t save_device_preferences(const DevicePreferences &value);
}
