#pragma once
#include "MeshCoreMessage.h"
#include "MeshCoreStorageConfig.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace meshcore::companion {
    inline uint64_t sync_id(const MessageSyncCandidate &c){return c.cli.id?c.cli.id:c.binary.id?c.binary.id:c.message.id;}
    // Pinned upstream companion protocol v14 (v1.19.0). No truncation, no key
    // disclosure. Preserve sender timestamp and encoded flood path length.
    inline size_t encode_message(const MessageSyncCandidate &candidate,uint8_t app_version,uint8_t *out,size_t cap){
        if(candidate.cli.id){
            const auto &r=candidate.cli;
            if(!out||(r.id&(cli_id_mask|binary_id_mask))!=cli_id_mask||(r.type!=1&&r.type!=3)||
                !r.length||r.length>cli_record_text_limit(r.type)||std::memchr(r.text,0,r.length)||r.text[r.length]!=0||
                (r.path_len!=0xff&&((r.path_len>>6)==3||size_t(r.path_len&63)*((r.path_len>>6)+1)>64)))return 0;
            const size_t header=1+(app_version>=3?3:0)+6+2+4;
            if(cap<header+r.length)return 0;
            size_t i=0;out[i++]=app_version>=3?16:7;
            if(app_version>=3){out[i++]=uint8_t(r.snr_q4);out[i++]=0;out[i++]=0;}
            std::memcpy(out+i,r.peer,6);i+=6;out[i++]=r.path_len;out[i++]=r.type;
            for(unsigned b=0;b<4;++b)out[i++]=uint8_t(r.sender_timestamp>>(8*b));
            std::memcpy(out+i,r.text,r.length);return i+r.length;
        }
        if(candidate.binary.id){
            const auto &b=candidate.binary;
            if(!out || b.length>binary_payload_max || candidate.channel_slot>=storage_config::max_channels || cap<size_t(9+b.length) || !(b.id&binary_id_mask))return 0;
            if(b.path_len!=0xff && ((b.path_len>>6)==3 || size_t(b.path_len&63)*((b.path_len>>6)+1)>64))return 0;
            out[0]=27;out[1]=uint8_t(b.snr_q4);out[2]=out[3]=0;out[4]=candidate.channel_slot;out[5]=b.path_len;
            out[6]=uint8_t(b.type);out[7]=uint8_t(b.type>>8);out[8]=b.length;
            std::memcpy(out+9,b.payload,b.length);return 9+b.length;
        }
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
