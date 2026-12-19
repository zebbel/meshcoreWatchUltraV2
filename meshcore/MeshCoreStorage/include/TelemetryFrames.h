#pragma once
#include "MeshCoreData.h"
#include <cmath>
#include <cstring>
namespace meshcore::telemetry {
constexpr uint8_t base=1,location=2,environment=4;
constexpr uint8_t request_type=3;
struct Sample {
    uint16_t battery_mv=0; // 0 = unavailable
    bool temperature_valid=false,position_valid=false,altitude_valid=false;
    float temperature_c=0;
    int32_t latitude_e6=0,longitude_e6=0,altitude_mm=0;
};
// Upstream modes: deny, contact flags (shifted one bit), allow known peers.
// RF policy additionally requires enabled position sharing. Invalid mode
// fails closed. Base permission is mandatory for *any* remote response.
inline uint8_t permissions(const NodeSettings &s,uint8_t flags,uint8_t inverse_mask){
    uint8_t result=0;
    for(unsigned i=0;i<3;++i){
        const uint8_t bit=uint8_t(1u<<i),mode=(s.telemetry_modes>>(2*i))&3;
        if(mode==2||(mode==1&&((flags>>1)&bit)))result|=bit;
    }
    result&=uint8_t(~inverse_mask);
    if(!s.share_position)result&=uint8_t(~location);
    return (result&base)?result:0;
}
inline bool request_valid(const uint8_t *p,size_t n){return p&&n>=2&&p[0]==request_type;}
inline void be16(uint8_t *p,uint16_t v){p[0]=uint8_t(v>>8);p[1]=uint8_t(v);}
inline void be24(uint8_t *p,int32_t v){const auto u=uint32_t(v);p[0]=uint8_t(u>>16);p[1]=uint8_t(u>>8);p[2]=uint8_t(u);}
// Channel 1, upstream Cayenne LPP types. No environmental sensors available.
// Max payload = voltage(4) + temperature(4) + GPS(11) = 19 bytes.
constexpr size_t max_lpp=19,max_response=4+max_lpp;
inline size_t encode(const Sample &s,uint8_t allowed,uint8_t *out,size_t cap){
    if(!out||!(allowed&base))return 0;
    uint8_t bytes[max_lpp]{};size_t i=0;
    if(s.battery_mv){bytes[i++]=1;bytes[i++]=116;be16(bytes+i,uint16_t(s.battery_mv/10));i+=2;}
    if(s.temperature_valid&&std::isfinite(s.temperature_c)&&s.temperature_c>=-3276.8f&&s.temperature_c<=3276.7f){
        const long t=std::lround(s.temperature_c*10);
        if(t>=-32768&&t<=32767){bytes[i++]=1;bytes[i++]=103;be16(bytes+i,uint16_t(int16_t(t)));i+=2;}
    }
    if((allowed&location)&&s.position_valid&&s.altitude_valid&&s.latitude_e6>=-90000000&&s.latitude_e6<=90000000&&
        s.longitude_e6>=-180000000&&s.longitude_e6<=180000000&&s.altitude_mm/10>=-8388608&&s.altitude_mm/10<=8388607){
        bytes[i++]=1;bytes[i++]=136;be24(bytes+i,s.latitude_e6/100);i+=3;
        be24(bytes+i,s.longitude_e6/100);i+=3;be24(bytes+i,s.altitude_mm/10);i+=3;
    }
    if(i>cap)return 0;
    std::memcpy(out,bytes,i);return i;
}
template<class Platform> Sample sample_base(const Platform &p){
    Sample out{};
    if(p.battery_mv)out.battery_mv=p.battery_mv();
    if(p.temperature_c)out.temperature_valid=p.temperature_c(out.temperature_c);
    return out;
}
template<class Position> void set_position(Sample &out,const Position &pos){
    out.position_valid=pos.valid;out.altitude_valid=pos.altitude_valid;
    out.latitude_e6=pos.latitude_e6;out.longitude_e6=pos.longitude_e6;out.altitude_mm=pos.altitude_mm;
}
// RF telemetry: sample only after request authorization, outside the dataset
// lock. The position callback may queue a refresh, never wait for GPS.
template<class Platform> Sample sample(const Platform &p,const NodeSettings &s,uint8_t allowed){
    if(!(allowed&base))return {};
    auto out=sample_base(p);
    if((allowed&location)&&s.share_position&&s.gps_source&&p.position){
        set_position(out,p.position(s));
    }
    return out;
}
// Only the authenticated Bluetooth self-telemetry handler may use this path.
// Actual GNSS observations, not the configured advert/manual location.
constexpr uint8_t self_allowed=base|location;
template<class Platform> Sample sample_local(const Platform &p,const NodeSettings &s){
    auto out=sample_base(p);
    if(p.local_gps_position)set_position(out,p.local_gps_position(s));
    return out;
}
template<class Read> uint8_t reply(const NodeSettings &s,uint8_t flags,uint32_t stamp,const uint8_t *p,size_t n,uint8_t *out,size_t cap,Read read){
    if(!out||cap<max_response||!request_valid(p,n))return 0;
    const uint8_t allowed=permissions(s,flags,p[1]);if(!allowed)return 0;
    const Sample data=read(allowed);
    const size_t count=encode(data,allowed,out+4,cap-4);
    // Do not generate a tag-only response: upstream app expects data after tag.
    if(!count)return 0;
    for(unsigned i=0;i<4;++i)out[i]=uint8_t(stamp>>(8*i));
    return uint8_t(4+count);
}
}
