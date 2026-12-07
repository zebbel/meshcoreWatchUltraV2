#pragma once
#include "CliRepository.h"
#include "MessageValidation.h"
#include "PacketPool.h"
#include "CryptoSupport.h"
#include "PacketData.h"
#include <helpers/BaseChatMesh.h>
namespace meshcore::engine {
    static_assert(cli_command_text_max==message_text_max);
    // Owner-only packet construction. Caller validates the
    // unique permanent peer, radio state, tuning and valid RTC before composing.
    inline esp_err_t queue_cli_packet(BaseChatMesh &chat,PacketPool &pool,const ContactInfo &peer,uint32_t stamp,uint8_t type,uint8_t attempt,const char *text,size_t len,MessageSendResult &out){
        out={};if(!stamp||!cli_type(type)||peer.type==ADV_TYPE_NONE||!valid_outgoing_text(text,len))return ESP_ERR_INVALID_ARG;
        if(!pool.getFreeCount())return ESP_ERR_NO_MEM;
        const int before=pool.getOutboundTotal();uint32_t timeout=0;
        auto cancel=[&](){while(pool.getOutboundTotal()>before){auto *p=pool.removeOutboundByIdx(before);if(!p)break;chat.releasePacket(p);}};
        char terminated[message_text_max+1]{};std::memcpy(terminated,text,len);
        const int sent=chat.sendCommandData(peer,stamp,attempt,type,terminated,timeout);
        meshcore_port::crypto::wipe(terminated,sizeof(terminated));
        if(sent==MSG_SEND_FAILED||pool.getOutboundTotal()!=before+1){cancel();return ESP_ERR_NO_MEM;}
        const auto *packet=pool.getOutboundByIdx(before);
        if(!packet||packet->getRawLength()>MAX_TRANS_UNIT||!timeout){cancel();return ESP_ERR_INVALID_STATE;}
        out.flood=sent==MSG_SEND_SENT_FLOOD;out.timeout_ms=timeout; // ACK=0; no text or tracker entry
        return ESP_OK;
    }
    inline bool capture_cli(CliRepository &repo,const ContactInfo &c,const mesh::Packet &p,uint32_t stamp,uint8_t type,const char *text,uint64_t text_before,uint64_t binary_before){
        if(c.type==ADV_TYPE_NONE||!text||!cli_type(type))return false;
        const size_t n=std::strlen(text);if(!n||n>cli_record_text_limit(type))return false;
        CliRecord r{};std::memcpy(r.peer,c.id.pub_key,32);r.type=type;r.length=uint8_t(n);
        std::memcpy(r.text,text,n);r.sender_timestamp=stamp;r.snr_q4=data_signal(p.getSNR()*4);
        r.path_len=p.isRouteFlood()?uint8_t(p.path_len):0xff;
        r.text_before_id=text_before;r.binary_before_sequence=binary_before;
        const bool ok=repo.retain(r);meshcore_port::crypto::wipe(&r,sizeof(r));return ok;
    }
}
