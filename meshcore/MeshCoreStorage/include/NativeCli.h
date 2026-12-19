#pragma once
#include "MeshCoreData.h"
#include "NativeIdentity.h"
#include "SettingsPolicy.h"
#include "DevicePreferences.h"
#include "GpsCliStatus.h"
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
    int timezone_quarters=0;
    bool remote=false;
    void *user=nullptr;
    esp_err_t (*apply)(void *,const NodeSettings &)=nullptr;
    esp_err_t (*pin)(void *,uint32_t)=nullptr;
    esp_err_t (*tz)(void *,int)=nullptr;
    esp_err_t (*reboot)(void *)=nullptr;
    esp_err_t (*power_off)(void *)=nullptr;
    esp_err_t (*gps_status)(GpsCliStatus &)=nullptr;
    esp_err_t (*request_gps_position)()=nullptr;
    esp_err_t (*request_gps_sync)()=nullptr;
    const char *ble_name=nullptr; // saved effective name, local CLI only
    esp_err_t (*set_ble_name)(void *,const char *)=nullptr;
};
inline bool number(const char *s,double &v){
    if(!s||!*s)return false;
    char *end=nullptr;errno=0;v=std::strtod(s,&end);
    return end!=s&&*end==0&&!errno&&std::isfinite(v);
}
inline bool integer(const char *s,int min,int max,int &v){double d;if(!number(s,d)||d<min||d>max||std::floor(d)!=d)return false;v=int(d);return true;}
// Strict decimal hours; accept exact quarter hours only, never round input.
inline bool parse_timezone_quarters(const char *p,int &out){
    if(!p||!*p)return false;
    const bool negative=*p=='-';if(*p=='+'||*p=='-')++p;
    int whole=0,frac=0,digits=0;bool have_whole=false;
    while(*p>='0'&&*p<='9'){
        have_whole=true;whole=whole*10+(*p++-'0');if(whole>14)return false;
    }
    if(*p=='.'){
        ++p;
        while(*p>='0'&&*p<='9'){
            const int d=*p++-'0';
            if(digits<2){frac=frac*10+d;++digits;}else if(d!=0)return false;
        }
        if(!digits)return false;
        if(digits==1)frac*=10;
    }
    if((!have_whole&&!digits)||*p||frac%25)return false;
    int value=whole*4+frac/25;if(negative)value=-value;
    if(!storage::valid_timezone_quarters(value))return false;
    out=value;return true;
}
inline bool radio_args(const char *s,RadioConfig &r){
    double v[4]{};for(size_t i=0;i<4;++i){char *end=nullptr;errno=0;v[i]=std::strtod(s,&end);
        if(end==s||errno||!std::isfinite(v[i])||*end!=(i==3?'\0':','))return false;
        s=end+(i!=3);}
    if(v[0]<150||v[0]>2500||v[1]<7||v[1]>500||v[2]<5||v[2]>12||v[3]<5||v[3]>8||std::floor(v[2])!=v[2]||std::floor(v[3])!=v[3])return false;
    r.frequency_hz=uint32_t(std::llround(v[0]*1000000));
    r.bandwidth_hz=uint32_t(std::llround(v[1]*1000));
    r.spreading_factor=uint8_t(v[2]);
    r.coding_rate=uint8_t(v[3]);
    return true;
}
inline bool safe_input(const char *s,size_t n) {
    if(!s||n<2||n>257)return false;
    for(size_t i=0;i<n;++i)if(static_cast<unsigned char>(s[i])<32||s[i]==127)return false;
    return true;
}
inline bool gps_fix_usable(const GpsCliStatus &s){
    using Fix=GpsCliStatus::Fix;
    return (s.fix==Fix::live||s.fix==Fix::cached)&&s.age_us>=0&&
        s.latitude_e7>=-900000000&&s.latitude_e7<=900000000&&
        s.longitude_e7>=-1800000000&&s.longitude_e7<=1800000000;
}
inline const char *gps_phase(GpsCliStatus::Phase phase){
    using Phase=GpsCliStatus::Phase;
    switch(phase){
        case Phase::disabled:return "disabled";
        case Phase::waiting:return "waiting";
        case Phase::acquiring:return "acquiring";
        case Phase::tracking:return "tracking";
        case Phase::releasing:return "releasing";
    }
    return "unknown";
}
inline void format_gps_status(const NodeSettings &saved,const GpsCliStatus &s,char *out,size_t cap){
    using Fix=GpsCliStatus::Fix;
    char mode[32]{},fix[48]{};
    if(saved.gps_on_demand)std::strcpy(mode,"on-demand");
    else if(saved.gps_interval_seconds==0)std::strcpy(mode,"continuous");
    else std::snprintf(mode,sizeof(mode),"periodic (%lus)",static_cast<unsigned long>(saved.gps_interval_seconds));
    if(gps_fix_usable(s))std::snprintf(fix,sizeof(fix),"%s fix, %u sats %llus ago",s.fix==Fix::live?"live":"cached",
        unsigned(s.satellites),static_cast<unsigned long long>(s.age_us/1000000));
    else std::strcpy(fix,s.fix==Fix::stale?"stale fix":"no fix");
    const bool pending=s.enabled!=saved.gps_enabled||s.interval_seconds!=saved.gps_interval_seconds||
        s.timeout_seconds!=saved.gps_timeout_seconds||s.on_demand!=saved.gps_on_demand;
    const char *power=!s.power_known?"unknown":s.powered?"on":"off";
    const char *stream=s.on_demand?(s.streaming?", UART streaming":", UART quiet"):"";
    const char *temporary=s.continuous_requested?", temporary continuous":s.position_requested?", one-shot":"";
    std::snprintf(out,cap,"> %s, %s, rx %s (%u), %s, %s%s%s%s",saved.gps_enabled?"on":"off",gps_phase(s.phase),
        power,unsigned(s.active_consumers),fix,mode,stream,temporary,pending?", config pending":"");
}
inline void format_gps_fix(const GpsCliStatus &s,char *out,size_t cap){
    using Fix=GpsCliStatus::Fix;
    if(gps_fix_usable(s)){
        const auto age=static_cast<unsigned long long>(s.age_us/1000000);
        if(s.fix==Fix::live)std::snprintf(out,cap,"> Fix (%u sat): %.6f, %.6f",unsigned(s.satellites),s.latitude_e7/1e7,s.longitude_e7/1e7);
        else std::snprintf(out,cap,"> Fix %llus ago (%u sat, cached): %.6f, %.6f",age,unsigned(s.satellites),s.latitude_e7/1e7,s.longitude_e7/1e7);
    }else if(s.fix==Fix::stale&&s.age_us>=0){
        std::snprintf(out,cap,"> No fix (stale, %llus ago)",static_cast<unsigned long long>(s.age_us/1000000));
    }else std::snprintf(out,cap,"> No fix (%s)",gps_phase(s.phase));
}
inline size_t run(Context ctx,const char *input,char *out,size_t cap){
    if(!input||!out||cap<4)return 0;
    char *const original=out;out[0]=0;while(*input==' ')++input;
    const size_t n=std::strlen(input);if(n>4&&input[2]=='|'){std::memcpy(out,input,3);out[3]=0;out+=3;cap-=3;input+=3;}
    auto say=[&](const char *s){std::snprintf(out,cap,"%s",s);};
    auto is=[&](const char *s){return std::strcmp(input,s)==0;};
    auto arg=[&](const char *s)->const char *{const auto n=std::strlen(s);return std::strncmp(input,s,n)==0?input+n:nullptr;};
    auto apply=[&](){const auto e=ctx.apply?ctx.apply(ctx.user,ctx.settings):ESP_ERR_NOT_SUPPORTED;say(e==ESP_OK?"OK":e==ESP_ERR_INVALID_ARG?"Error, invalid value":"Error, unavailable or busy");};
    auto set_integer=[&](const char *text,int low,int high,auto &field){
        int value=0;
        if(!integer(text,low,high,value)){say("Error, invalid value");return;}
        field=value;
        apply();
    };
    auto &s=ctx.settings;const char *p=nullptr;double d=0;int i=0;
    if(is("board"))say(board_identification);
    else if(is("ver"))std::snprintf(out,cap,"%s (Build: %s)",firmware_identification,__DATE__);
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
    else if(is("get tz.offset"))std::snprintf(out,cap,ctx.timezone_quarters%2?"> %.2f":"> %.1f",ctx.timezone_quarters/4.0);
    else if((p=arg("set name "))){const size_t len=std::strlen(p);if(!len||len>=sizeof(s.node_name))say("Error, invalid name");else {std::memset(s.node_name,0,sizeof(s.node_name));std::memcpy(s.node_name,p,len);apply();}}
    else if(ctx.remote){say("Error: restricted");}
    // Automatic contact removal is a local administrative preference only.
    else if(is("get repeater.retention")){
        if(!s.repeater_retention_seconds)say("> 0 (off)");
        else std::snprintf(out,cap,"> %lu",static_cast<unsigned long>(s.repeater_retention_seconds));
    }
    else if((p=arg("set repeater.retention "))){
        uint32_t seconds=0;
        if(std::strcmp(p,"off")==0 || storage::parse_repeater_duration(p,std::strlen(p),max_repeater_retention_seconds,seconds)){
            s.repeater_retention_seconds=seconds;apply();
        }else say("Error, invalid repeater retention");
    }
    else if(is("get repeater.cleanup.interval"))std::snprintf(out,cap,"> %lu",static_cast<unsigned long>(s.repeater_cleanup_interval_seconds));
    else if((p=arg("set repeater.cleanup.interval "))){
        uint32_t seconds=0;
        if(storage::parse_repeater_duration(p,std::strlen(p),max_repeater_cleanup_interval_seconds,seconds) &&
            storage::valid_repeater_cleanup_interval(seconds)){
            s.repeater_cleanup_interval_seconds=seconds;apply();
        }else say("Error, invalid repeater cleanup interval");
    }
    // Keep every GPS command behind the existing RF remote restriction. A
    // local authenticated phone can inspect its own fix even with sharing off;
    // this does not change location source/sharing or emit any mesh packet.
    else if(is("gps")||is("gps fix")){
        GpsCliStatus status{};
        if(!ctx.gps_status)say("Error, gps provider not found");
        else if(ctx.gps_status(status)!=ESP_OK)say("Error, gps unavailable or busy");
        else if(is("gps"))format_gps_status(s,status,out,cap);
        else if(s.gps_enabled && s.gps_on_demand && status.on_demand && status.enabled &&
                !gps_fix_usable(status) && ctx.request_gps_position){
            say(ctx.request_gps_position()==ESP_OK?"> No fresh fix; refresh queued":"Error, gps unavailable or busy");
        }else format_gps_fix(status,out,cap);
    }
    else if(is("gps once")||is("gps once -s")){
        const bool sync=is("gps once -s");
        if(!ctx.request_gps_position||(sync&&!ctx.request_gps_sync))say("Error, gps provider not found");
        else if(ctx.request_gps_position()!=ESP_OK)say("Error, gps unavailable or busy");
        else if(!sync)say("OK - position acquisition queued");
        else if(ctx.request_gps_sync()!=ESP_OK)say("Position queued; error, time sync unavailable or busy");
        else say("OK - position acquisition and time sync queued");
    }
    else if(is("gps sync")){
        if(!ctx.request_gps_sync)say("Error, gps provider not found");
        else say(ctx.request_gps_sync()==ESP_OK?"OK - time sync queued":"Error, time sync unavailable or busy");
    }
    else if(is("gps mode")){
        say(s.gps_on_demand?"> on-demand":s.gps_interval_seconds?"> periodic":"> continuous");
    }
    else if((p=arg("gps mode "))){
        if(std::strcmp(p,"on-demand")==0){s.gps_on_demand=true;s.gps_enabled=true;apply();}
        else if(std::strcmp(p,"continuous")==0){s.gps_on_demand=false;s.gps_interval_seconds=0;s.gps_enabled=true;apply();}
        else if(std::strcmp(p,"periodic")==0){
            s.gps_on_demand=false;
            if(!s.gps_interval_seconds)s.gps_interval_seconds=default_gps_interval_seconds;
            s.gps_enabled=true;apply();
        }else say("Error, invalid gps mode");
    }
    else if(is("gps period")){
        if(s.gps_on_demand)std::snprintf(out,cap,"> %lu (on-demand; saved period)",static_cast<unsigned long>(s.gps_interval_seconds));
        else if(s.gps_interval_seconds==0)say("> 0 (continuous)");
        else std::snprintf(out,cap,"> %lu",static_cast<unsigned long>(s.gps_interval_seconds));
    }
    else if((p=arg("gps period "))){
        uint32_t interval=0;
        if(storage::parse_gps_period(p,std::strlen(p),interval)){
            // Match upstream: setting a period also enables saved acquisition.
            // Apply both settings atomically through the existing owner path.
            s.gps_interval_seconds=interval;s.gps_enabled=true;s.gps_on_demand=false;apply();
        }else say("Error, invalid gps period");
    }
    else if(is("gps timeout"))std::snprintf(out,cap,"> %lu",static_cast<unsigned long>(s.gps_timeout_seconds));
    else if((p=arg("gps timeout "))){
        uint32_t seconds=0;
        if(storage::parse_gps_timeout(p,std::strlen(p),seconds)){s.gps_timeout_seconds=seconds;apply();}
        else say("Error, invalid gps timeout (30-900s)");
    }
    else if(is("get gps"))std::snprintf(out,cap,"> %s",s.gps_enabled?"on":"off");
    else if(is("get gps.interval"))std::snprintf(out,cap,"> %lu",static_cast<unsigned long>(s.gps_interval_seconds));
    else if(is("gps on")||is("gps off")){s.gps_enabled=is("gps on");apply();}
    else if((p=arg("set gps.interval "))){
        uint32_t interval=0;
        if(storage::parse_gps_interval(p,std::strlen(p),interval)){s.gps_interval_seconds=interval;s.gps_on_demand=false;apply();}
        else say("Error, invalid value");
    }
    else if((p=arg("set radio "))){if(radio_args(p,s.radio))apply();else say("Error, invalid radio params");}
    else if((p=arg("set tx ")))set_integer(p,-128,127,s.radio.tx_power_dbm);
    else if((p=arg("set af "))){if(number(p,d)&&d>=0&&d<=9){s.airtime_factor_milli=uint32_t(std::llround(d*1000));apply();}else say("Error, invalid value");}
    else if((p=arg("set dutycycle "))){if(number(p,d)&&d>=1&&d<=100){s.airtime_factor_milli=uint32_t(std::llround((100/d-1)*1000));apply();}else say("Error, invalid value");}
    else if((p=arg("set rxdelay "))){if(number(p,d)&&d>=0&&d<=double(storage::max_rx_delay_milli)/1000){s.rx_delay_milli=uint32_t(std::llround(d*1000));apply();}else say("Error, invalid value");}
    else if((p=arg("set path.hash.mode ")))set_integer(p,0,2,s.path_hash_mode);
    else if((p=arg("set multi.acks ")))set_integer(p,0,255,s.multi_acks);
    else if((p=arg("set cad "))){
        const bool on=std::strcmp(p,"on")==0;
        if(on||std::strcmp(p,"off")==0){s.cad_enabled=on;apply();}
        else say("Error, invalid value");
    }
    else if((p=arg("set pin "))){say(integer(p,0,999999,i)&&storage::valid_pin(uint32_t(i))&&ctx.pin&&ctx.pin(ctx.user,uint32_t(i))==ESP_OK?"OK - reboot to apply":"Error, invalid PIN or storage unavailable");}
    else if((p=arg("set tz.offset "))){say(parse_timezone_quarters(p,i)&&ctx.tz&&ctx.tz(ctx.user,i)==ESP_OK?"OK":"Error, invalid timezone or storage unavailable");}
    else if(is("get ble.name")){
        if(ctx.ble_name&&ctx.ble_name[0])std::snprintf(out,cap,"> %s",ctx.ble_name);
        else say("Error, unavailable or busy");
    }
    else if(is("set ble.name")||(p=arg("set ble.name "))){
        const char *name=is("set ble.name")?"":p;
        if(!storage::valid_ble_name(name))say("Error, invalid BLE name (max 29 bytes)");
        else if(!ctx.set_ble_name||ctx.set_ble_name(ctx.user,name)!=ESP_OK)say("Error, unavailable or busy");
        else say("OK - reboot to apply");
    }
    else if(is("reboot")){say(ctx.reboot&&ctx.reboot(ctx.user)==ESP_OK?"OK":"Error, unavailable or busy");}
    else if(is("poweroff")||is("shutdown")){say(ctx.power_off&&ctx.power_off(ctx.user)==ESP_OK?"OK":"Error, unavailable or busy");}
    else if(arg("get int.thresh")||arg("set int.thresh ")||arg("get radio.rxgain")||arg("set radio.rxgain ")||arg("get agc.reset.interval")||arg("set agc.reset.interval ")||arg("get txdelay")||arg("set txdelay ")||arg("get direct.txdelay")||arg("set direct.txdelay "))say("Error: unsupported");
    else say("Unknown command");
    return std::strlen(original);
}
}
