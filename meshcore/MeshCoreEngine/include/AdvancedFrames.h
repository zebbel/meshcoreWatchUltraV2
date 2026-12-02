#pragma once
#include "AdvancedState.h"
namespace meshcore::engine {
    // Input is authenticated upstream plaintext (including cipher padding).
    // Preserve the pinned companion layout; never guess an unpadded binary length.
    inline bool encode_advanced_peer(uint8_t command,uint32_t session,const uint8_t *peer,const uint8_t *data,size_t len,AdvancedFrame &out){
        out={};if(!peer||!data||len<5||len>184)return false;
        out.session=session;auto *o=out.bytes;
        if(command==26){
            o[0]=0x86;std::memcpy(o+2,peer,6);out.length=8;
            if(len>=6&&data[4]=='O'&&data[5]=='K')o[0]=0x85;
            else if(data[4]==0){
                if(len<13){out={};return false;}
                o[0]=0x85;o[1]=data[6];std::memcpy(o+8,data,4);o[12]=data[7];o[13]=data[12];out.length=14;
            }
        }else if(command==27||command==39){
            o[0]=command==27?0x87:0x8b;std::memcpy(o+2,peer,6);std::memcpy(o+8,data+4,len-4);out.length=uint16_t(len+4);
        }else if(command==50||command==57){o[0]=0x8c;std::memcpy(o+2,data,len);out.length=uint16_t(len+2);}
        else{out={};return false;}
        return true;
    }
    inline bool advanced_path_bytes(uint8_t encoded,size_t &bytes){bytes=size_t((encoded>>6)+1)*(encoded&63);return (encoded>>6)<3&&bytes<=64;}
    inline bool encode_discovered_path(uint32_t session,const uint8_t *peer,uint8_t out_len,const uint8_t *out_path,uint8_t in_len,const uint8_t *in_path,AdvancedFrame &out){
        out={};size_t a=0,b=0;if(!peer||!out_path||!in_path||!advanced_path_bytes(out_len,a)||!advanced_path_bytes(in_len,b))return false;
        out.session=session;auto *o=out.bytes;o[0]=0x8d;std::memcpy(o+2,peer,6);size_t i=8;
        o[i++]=out_len;std::memcpy(o+i,out_path,a);i+=a;o[i++]=in_len;std::memcpy(o+i,in_path,b);i+=b;out.length=uint16_t(i);return true;
    }
    inline bool encode_advanced_trace(uint32_t session,uint32_t tag,uint32_t auth,uint8_t flags,const uint8_t *hashes,size_t len,const uint8_t *snrs,size_t count,int8_t final_snr,AdvancedFrame &out){
        out={};const size_t step=size_t(1)<<(flags&3);
        if(!hashes||!snrs||!len||len>175||len%step||count!=len/step||count>=64||len+count+13>sizeof(out.bytes))return false;
        out.session=session;auto *o=out.bytes;o[0]=0x89;o[2]=uint8_t(len);o[3]=flags;advanced_put32(o+4,tag);advanced_put32(o+8,auth);
        std::memcpy(o+12,hashes,len);std::memcpy(o+12+len,snrs,count);o[12+len+count]=uint8_t(final_snr);out.length=uint16_t(13+len+count);return true;
    }
}
