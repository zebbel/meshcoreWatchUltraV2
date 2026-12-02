#pragma once
#include "MeshCoreMessage.h"
#include <cstring>
#include <stddef.h>
#include <stdint.h>

namespace meshcore::engine {
    // Validate before the upstream callback that automatically generates an ACK.
    // Upstream plaintext is block padded; the first NUL ends the message.
    inline bool valid_message_text(const uint8_t *data,size_t len,size_t prefix){
        if(!data || len<=prefix)return false;
        const auto *text=data+prefix;
        const auto *end=static_cast<const uint8_t *>(std::memchr(text,0,len-prefix));
        const size_t n=end?size_t(end-text):len-prefix;
        return n>0 && n<=message_text_max;
    }
    inline bool valid_outgoing_text(const char *text,size_t len,size_t limit=message_text_max){
        return text && len>0 && len<=limit && !std::memchr(text,0,len);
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
