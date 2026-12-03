#pragma once
#include "MeshCoreData.h"
#include "SettingsPolicy.h"
#include "DevicePreferences.h"
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cerrno>
namespace meshcore::cli {
// No shell, no filesystem access; explicit command grammar. Only the local
// caller may supply hardware-changing or NVS callbacks. Remote caller holds
// the existing dataset lock and can mutate only the name in RAM.
struct Context {
    NodeSettings settings;
    int timezone=0;
    bool remote=false;
    void *user=nullptr;
    esp_err_t (*apply)(void *,const NodeSettings &)=nullptr;
    esp_err_t (*pin)(void *,uint32_t)=nullptr;
    esp_err_t (*tz)(void *,int)=nullptr;
    esp_err_t (*reboot)(void *)=nullptr;
    esp_err_t (*power_off)(void *)=nullptr;
};
inline bool number(const char *s,double &v){
    if(!s||!*s)return false;
    char *end=nullptr;errno=0;v=std::strtod(s,&end);
    return end!=s&&*end==0&&!errno&&std::isfinite(v);
}
inline bool integer(const char *s,int min,int max,int &v){double d;if(!number(s,d)||d<min||d>max||std::floor(d)!=d)return false;v=int(d);return true;}
inline bool radio_args(const char *s,RadioConfig &r){
    double v[4]{};for(size_t i=0;i<4;++i){char *end=nullptr;errno=0;v[i]=std::strtod(s,&end);
        if(end==s||errno||!std::isfinite(v[i])||*end!=(i==3?'\0':','))return false;
        s=end+(i!=3);}
    if(v[0]<150||v[0]>2500||v[1]<7||v[1]>500||v[2]<5||v[2]>12||v[3]<5||v[3]>8||std::floor(v[2])!=v[2]||std::floor(v[3])!=v[3])return false;
    r.frequency_hz=uint32_t(std::llround(v[0]*1000000));r.bandwidth_hz=uint32_t(std::llround(v[1]*1000));r.spreading_factor=uint8_t(v[2]);r.coding_rate=uint8_t(v[3]);return true;
}
inline bool safe_input(const char *s,size_t n){if(!s||n<2||n>257)return false;for(size_t i=0;i<n;++i)if(static_cast<unsigned char>(s[i])<32||s[i]==127)return false;return true;}
inline size_t run(Context ctx,const char *input,char *out,size_t cap){
    if(!input||!out||cap<4)return 0;
    char *const original=out;out[0]=0;while(*input==' ')++input;
    const size_t n=std::strlen(input);if(n>4&&input[2]=='|'){std::memcpy(out,input,3);out[3]=0;out+=3;cap-=3;input+=3;}
    auto say=[&](const char *s){std::snprintf(out,cap,"%s",s);};
    auto is=[&](const char *s){return std::strcmp(input,s)==0;};
    auto arg=[&](const char *s)->const char *{const auto n=std::strlen(s);return std::strncmp(input,s,n)==0?input+n:nullptr;};
    auto apply=[&](){const auto e=ctx.apply?ctx.apply(ctx.user,ctx.settings):ESP_ERR_NOT_SUPPORTED;say(e==ESP_OK?"OK":e==ESP_ERR_INVALID_ARG?"Error, invalid value":"Error, unavailable or busy");};
    auto &s=ctx.settings;const char *p=nullptr;double d=0;int i=0;
    if(is("board"))say("LilyGO T-Watch Ultra");
    else if(is("ver"))std::snprintf(out,cap,"native-v2/4.6.6 (Build: %s)",__DATE__);
    else if(is("get name"))std::snprintf(out,cap,"> %s",s.node_name);
    else if(is("get radio"))std::snprintf(out,cap,"> %.3f,%.3f,%u,%u",double(s.radio.frequency_hz)/1000000,double(s.radio.bandwidth_hz)/1000,unsigned(s.radio.spreading_factor),unsigned(s.radio.coding_rate));
    else if(is("get freq"))std::snprintf(out,cap,"> %.3f",double(s.radio.frequency_hz)/1000000);
    else if(is("get tx"))std::snprintf(out,cap,"> %d",int(s.radio.tx_power_dbm));
    else if(is("get af"))std::snprintf(out,cap,"> %.3f",double(s.airtime_factor_milli)/1000);
    else if(is("get dutycycle"))std::snprintf(out,cap,"> %.1f%%",100000.0/(1000.0+s.airtime_factor_milli));
    else if(is("get rxdelay"))std::snprintf(out,cap,"> %.3f",double(s.rx_delay_milli)/1000);
    else if(is("get path.hash.mode"))std::snprintf(out,cap,"> %u",unsigned(s.path_hash_mode));
    else if(is("get multi.acks"))std::snprintf(out,cap,"> %u",unsigned(s.multi_acks));
    else if(is("get cad"))std::snprintf(out,cap,"> %s",s.cad_enabled?"on":"off");
    else if(is("get tz.offset"))std::snprintf(out,cap,"> %d",ctx.timezone);
    else if((p=arg("set name "))){const size_t len=std::strlen(p);if(!len||len>=sizeof(s.node_name))say("Error, invalid name");else {std::memset(s.node_name,0,sizeof(s.node_name));std::memcpy(s.node_name,p,len);apply();}}
    else if(ctx.remote){say("Error: restricted");}
    else if(is("get gps"))std::snprintf(out,cap,"> %s",s.gps_enabled?"on":"off");
    else if(is("get gps.interval"))std::snprintf(out,cap,"> %lu",static_cast<unsigned long>(s.gps_interval_seconds));
    else if(is("gps on")||is("gps off")){s.gps_enabled=is("gps on");apply();}
    else if((p=arg("set gps.interval "))){
        uint32_t interval=0;
        if(storage::parse_gps_interval(p,std::strlen(p),interval)){s.gps_interval_seconds=interval;apply();}
        else say("Error, invalid value");
    }
    else if((p=arg("set radio "))){if(radio_args(p,s.radio))apply();else say("Error, invalid radio params");}
    else if((p=arg("set tx "))){if(integer(p,-128,127,i)){s.radio.tx_power_dbm=int8_t(i);apply();}else say("Error, invalid value");}
    else if((p=arg("set af "))){if(number(p,d)&&d>=0&&d<=9){s.airtime_factor_milli=uint32_t(std::llround(d*1000));apply();}else say("Error, invalid value");}
    else if((p=arg("set dutycycle "))){if(number(p,d)&&d>=1&&d<=100){s.airtime_factor_milli=uint32_t(std::llround((100/d-1)*1000));apply();}else say("Error, invalid value");}
    else if((p=arg("set rxdelay "))){if(number(p,d)&&d>=0&&d<=double(storage::max_rx_delay_milli)/1000){s.rx_delay_milli=uint32_t(std::llround(d*1000));apply();}else say("Error, invalid value");}
    else if((p=arg("set path.hash.mode "))){if(integer(p,0,2,i)){s.path_hash_mode=uint8_t(i);apply();}else say("Error, invalid value");}
    else if((p=arg("set multi.acks "))){if(integer(p,0,255,i)){s.multi_acks=uint8_t(i);apply();}else say("Error, invalid value");}
    else if((p=arg("set cad "))){if(!std::strcmp(p,"on")||!std::strcmp(p,"off")){s.cad_enabled=*p=='o'&&p[1]=='n';apply();}else say("Error, invalid value");}
    else if((p=arg("set pin "))){say(integer(p,0,999999,i)&&storage::valid_pin(uint32_t(i))&&ctx.pin&&ctx.pin(ctx.user,uint32_t(i))==ESP_OK?"OK - reboot to apply":"Error, invalid PIN or storage unavailable");}
    else if((p=arg("set tz.offset "))){say(integer(p,-12,14,i)&&ctx.tz&&ctx.tz(ctx.user,i)==ESP_OK?"OK":"Error, invalid timezone or storage unavailable");}
    else if(is("reboot")){say(ctx.reboot&&ctx.reboot(ctx.user)==ESP_OK?"OK":"Error, unavailable or busy");}
    else if(is("poweroff")||is("shutdown")){say(ctx.power_off&&ctx.power_off(ctx.user)==ESP_OK?"OK":"Error, unavailable or busy");}
    else if(arg("get int.thresh")||arg("set int.thresh ")||arg("get radio.rxgain")||arg("set radio.rxgain ")||arg("get agc.reset.interval")||arg("set agc.reset.interval ")||arg("get txdelay")||arg("set txdelay ")||arg("get direct.txdelay")||arg("set direct.txdelay "))say("Error: unsupported");
    else say("Unknown command");
    return std::strlen(original);
}
}
