#pragma once
#include "MeshCoreMessage.h"
#include <cstring>
#include <stddef.h>
#include <stdint.h>

namespace meshcore::engine {
    // Length-bounded UTF-8 scalar validation. Match upstream text control
    // policy (TAB/LF/CR permitted), additionally reject overlong encodings,
    // surrogate code points and values beyond U+10FFFF. No NUL inside text.
    inline bool valid_utf8_text(const uint8_t *text,size_t n){
        if(!text || !n)return false;
        for(size_t i=0;i<n;){
            const uint8_t first=text[i];
            if(first<0x20 && first!='\t' && first!='\n' && first!='\r')return false;
            if(first<=0x7f){++i;continue;}
            const size_t width=first>=0xc2&&first<=0xdf?2:
                first>=0xe0&&first<=0xef?3:first>=0xf0&&first<=0xf4?4:0;
            if(!width || width>n-i)return false;
            for(size_t j=1;j<width;++j)if((text[i+j]&0xc0)!=0x80)return false;
            const uint8_t second=text[i+1];
            if((first==0xe0&&second<0xa0)||(first==0xed&&second>0x9f)||
               (first==0xf0&&second<0x90)||(first==0xf4&&second>0x8f))return false;
            i+=width;
        }
        return true;
    }
    // Validate before the upstream callback that automatically generates an ACK
    // or executes CLI. Text may fill the plaintext exactly (no NUL). After the
    // first NUL only zero padding is legal, except the optional extended attempt
    // immediately following the terminator in private traffic (v1.19.0).
    inline bool valid_message_text(const uint8_t *data,size_t len,size_t prefix,
                                   size_t limit=message_text_max,bool allow_attempt=false){
        if(!data || len<=prefix)return false;
        const auto *text=data+prefix;const size_t available=len-prefix;
        const auto *end=static_cast<const uint8_t *>(std::memchr(text,0,available));
        const size_t n=end?size_t(end-text):available;
        if(n>limit || !valid_utf8_text(text,n))return false;
        if(end)for(size_t i=n+1;i<available;++i){
            if(!text[i])continue;
            if(!allow_attempt || i!=n+1 || text[i]<4 || text[i]==0xff)return false;
        }
        return true;
    }
    inline bool valid_outgoing_text(const char *text,size_t len,size_t limit=message_text_max){
        return len<=limit && valid_utf8_text(reinterpret_cast<const uint8_t *>(text),len);
    }
    inline bool valid_encrypted_path_data(const uint8_t *data,size_t len,uint8_t ack_type,uint8_t response_type=0xff){
        if(!data || len<2)return false;
        const unsigned mode=data[0]>>6;
        const size_t bytes=size_t(mode+1)*(data[0]&63);
        if(mode>=3 || bytes>64 || bytes+2>len)return false;
        const uint8_t extra=data[1+bytes]&0x0f;
        return extra==0 || ((extra==ack_type || (response_type!=0xff && extra==response_type)) && len>=bytes+2+4);
    }
}
