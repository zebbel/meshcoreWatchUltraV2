#pragma once
#include "MeshCoreData.h"
#include <algorithm>
#include <cstring>
namespace meshcore::companion {
// Firmware protocol capability is independent of the app's requested version.
constexpr uint8_t advertised_protocol=14;
constexpr uint8_t candidate_protocol=advertised_protocol; // retained source compatibility
inline constexpr char firmware_identification[]="native-v2/4.6.7c";
static_assert(sizeof(firmware_identification)<=20, "DEVICE_QUERY firmware field overflow");
constexpr size_t device_info_v7_size=80,device_info_v14_size=82;
constexpr bool known_command(uint8_t id){return (id>=1&&id<=43)||(id>=50&&id<=52)||(id>=54&&id<=66);}
// Accepted wire lengths, including the command byte. Content checks remain
// in the owning handler (keys, routes, enums, text, state and authentication).
// This also rejects malformed delegated commands before touching radio state.
constexpr bool valid_command_length(uint8_t id,size_t n){
    if(!n||n>258)return false;
    switch(id){
        case 1:return n>=8;
        case 2:return n>=14&&n<=173;
        case 3:return n>=8&&n<=167;
        case 4:return n==1||n==5;
        case 5:case 10:case 20:case 23:case 33:case 35:case 40:case 43:case 59:case 60:case 64:return n==1;
        case 6:case 37:return n==5;
        case 7:return n==1||n==2;
        case 58:return n==2||n==3;
        case 8:return n>=2&&n<=32;
        case 9:return n==136||n==144||n==148;
        case 11:return n==11||n==12;
        case 12:case 31:case 56:return n==2;
        case 13:case 15:case 16:case 27:case 28:case 29:case 30:return n==33;
        case 14:return n==9||n==13;
        case 17:return n==1||n==33;
        case 18:return n>=104&&n<=256;
        case 19:return n==7;
        case 21:return n==9;
        case 22:return n>=2;
        case 24:return n==65;
        case 25:return n>=6&&n<=250;
        case 26:return n>=33&&n<=48;
        case 32:return n==50||n==66;
        case 34:return n>=2;
        case 36:return n>=11&&n<=185;
        case 38:return n>=2&&n<=5;
        case 39:return n==4||n==36;
        case 41:return n==6||n==7||n==13||n==14;
        case 42:case 52:return n==34;
        case 50:return n>=34&&n<=201;
        case 51:return n==6;
        case 54:return n==2||n==18;
        case 55:return n>=2&&n<=185;
        case 57:return n>=34&&n<=165;
        case 61:return n==3;
        case 62:return n>=5&&n<=234;
        case 63:return n==1||n==48;
        case 65:return n>=5&&n<=257;
        case 66:return n>=3;
        default:return false;
    }
}
inline void info_text(uint8_t *p,size_t n,const char *s){std::memset(p,0,n);if(s)std::memcpy(p,s,std::min(n-1,std::strlen(s)));}
inline size_t device_info(uint8_t protocol,const NodeSettings &s,uint32_t pin,const char *date,const char *manufacturer,const char *firmware,uint8_t *out,size_t cap){
    const size_t n=protocol>=9?device_info_v14_size:device_info_v7_size;
    if(!out||cap<n||s.path_hash_mode>2)return 0;
    static_assert(storage_config::max_contacts%2==0&&storage_config::max_contacts<=510);
    static_assert(storage_config::max_channels<=255);
    std::memset(out,0,n);out[0]=13;out[1]=protocol;out[2]=uint8_t(storage_config::max_contacts/2);out[3]=uint8_t(storage_config::max_channels);
    for(unsigned i=0;i<4;++i)out[4+i]=uint8_t(pin>>(8*i));
    info_text(out+8,12,date);info_text(out+20,40,manufacturer);info_text(out+60,20,firmware);
    if(n==device_info_v14_size){out[80]=0;out[81]=s.path_hash_mode;}
    return n;
}
}
