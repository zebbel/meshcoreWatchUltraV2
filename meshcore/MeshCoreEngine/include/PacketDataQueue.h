#pragma once
#include "PacketData.h"
#include "PacketPool.h"
#include "MeshCoreStorageConfig.h"
#include "CryptoSupport.h"
#include <helpers/BaseChatMesh.h>
#include "esp_err.h"
namespace meshcore::engine {
    // Shared by native owner and isolated upstream fixture. Caller validates
    // authenticated session, radio state and tuning; d came from strict parser.
    inline esp_err_t queue_data_packet(BaseChatMesh &chat,PacketPool &pool,const DataCommand &d){
        static_assert(MAX_PACKET_PAYLOAD==184 && MAX_TRANS_UNIT==255 && MAX_PATH_SIZE==64);
        static_assert(binary_payload_max==MAX_GROUP_DATA_LENGTH);
        if(!pool.getFreeCount())return ESP_ERR_NO_MEM;
        const int before=pool.getOutboundTotal();
        auto cancel=[&](){while(pool.getOutboundTotal()>before){auto *p=pool.removeOutboundByIdx(before);if(!p)break;chat.releasePacket(p);}};
        uint8_t path[64]{};size_t bytes=0;
        if(d.path&&d.path_len!=0xff){if(!data_path_bytes(d.path_len,bytes))return ESP_ERR_INVALID_ARG;std::memcpy(path,d.path,bytes);}
        if(d.cmd==62){
            ChannelDetails channel{};
            if(d.channel>=storage_config::max_channels||!chat.getChannel(d.channel,channel)||!channel.name[0]){meshcore_port::crypto::wipe(&channel,sizeof(channel));return ESP_ERR_NOT_FOUND;}
            const bool ok=chat.sendGroupData(channel.channel,path,d.path_len,d.type,d.payload,int(d.length));
            meshcore_port::crypto::wipe(&channel,sizeof(channel));if(!ok){cancel();return ESP_ERR_NO_MEM;}
        }else if(d.cmd==65){
            auto *packet=chat.obtainNewPacket();if(!packet)return ESP_ERR_NO_MEM;
            if(!chat.tryParsePacket(packet,d.payload,int(d.length))){chat.releasePacket(packet);return ESP_ERR_INVALID_ARG;}
            chat.sendPacket(packet,d.priority,0);
        }else if(d.cmd==25||d.cmd==55){
            auto *packet=d.cmd==25?chat.createRawData(d.payload,d.length):chat.createControlData(d.payload,d.length);
            if(!packet)return ESP_ERR_NO_MEM;
            if(d.cmd==25)chat.sendDirect(packet,path,d.path_len);else chat.sendZeroHop(packet);
        }else return ESP_ERR_INVALID_ARG;
        if(pool.getOutboundTotal()!=before+1){cancel();return ESP_ERR_NO_MEM;}
        const auto *packet=pool.getOutboundByIdx(before);
        if(!packet||packet->getRawLength()>MAX_TRANS_UNIT){cancel();return ESP_ERR_INVALID_SIZE;}
        return ESP_OK;
    }
}
