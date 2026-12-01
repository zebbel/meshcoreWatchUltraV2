#pragma once
#include "MeshCoreMessage.h"
#include "MeshCoreStorageConfig.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace meshcore::companion {
    // Pinned upstream companion protocol (75b04ef0). No truncation, no key
    // disclosure. Preserve sender timestamp and encoded flood path length.
    inline size_t encode_message(const MessageSyncCandidate &candidate,uint8_t app_version,uint8_t *out,size_t cap){
        const auto &r=candidate.message;
        if(!out || !r.id || r.outgoing || r.companion_synced)return 0;
        const bool channel=r.kind==MessageKind::channel,signed_dm=r.kind==MessageKind::signed_direct;
        if(!channel && !signed_dm && r.kind!=MessageKind::direct)return 0;
        if(channel && candidate.channel_slot>=storage_config::max_channels)return 0;
        if(r.path_len!=0xff && ((r.path_len>>6)==3 || size_t(r.path_len&63)*((r.path_len>>6)+1)>sizeof(r.path)))return 0;
        const auto *end=static_cast<const char *>(std::memchr(r.text,0,sizeof(r.text)));
        if(!end || end==r.text)return 0;
        const size_t n=size_t(end-r.text),header=1+(app_version>=3?3:0)+(channel?1:6)+2+4+(signed_dm?4:0);
        if(header+n>cap)return 0;
        size_t i=0;out[i++]=app_version>=3?(channel?17:16):(channel?8:7);
        if(app_version>=3){
            const float snr=r.snr_db*4.f;
            out[i++]=uint8_t(std::isfinite(snr)?int8_t(std::max(-128.f,std::min(127.f,snr))):0);
            out[i++]=0;out[i++]=0;
        }
        if(channel)out[i++]=candidate.channel_slot;
        else{std::memcpy(out+i,r.conversation,6);i+=6;}
        out[i++]=r.path_len;out[i++]=signed_dm?2:0;
        for(unsigned b=0;b<4;++b)out[i++]=uint8_t(r.sender_timestamp>>(8*b));
        if(signed_dm){std::memcpy(out+i,r.signed_sender_prefix,4);i+=4;}
        std::memcpy(out+i,r.text,n);return i+n;
    }
}
