#include "EngineInternal.h"
#include "PacketDataQueue.h"
#include "MessageValidation.h"
namespace meshcore::engine {
    using namespace internal;
    void NativeEngine::Chat::onGroupDataRecv(mesh::Packet *p,uint8_t type,const mesh::GroupChannel &ch,uint8_t *data,size_t len){
        if(type==PAYLOAD_TYPE_GRP_DATA){
            // Validate declared payload length before forwarding to upstream.
            if(!valid_binary_plain(data,len)){++owner_.status_.messages_rejected;return;}
            BaseChatMesh::onGroupDataRecv(p,type,ch,data,len);return;
        }
        if(type!=PAYLOAD_TYPE_GRP_TXT || !data || len<=5 || len>MAX_PACKET_PAYLOAD || (data[4]>>2)!=0 || !valid_message_text(data,len,5)){
            ++owner_.status_.messages_rejected;return;
        }
        uint8_t checked[MAX_PACKET_PAYLOAD+2]{};std::memcpy(checked,data,len);
        BaseChatMesh::onGroupDataRecv(p,type,ch,checked,len);
        meshcore_port::crypto::wipe(checked,sizeof(checked));
    }
    void NativeEngine::Chat::onRawDataRecv(mesh::Packet *p){
        owner_.data_push_.push(0x84,p->getSNR(),owner_.received_rssi_,0xff,p->payload,p->payload_len);
    }
    void NativeEngine::Chat::onControlDataRecv(mesh::Packet *p){
        owner_.data_push_.push(0x8e,p->getSNR(),owner_.received_rssi_,uint8_t(p->path_len),p->payload,p->payload_len);
    }
    void NativeEngine::Chat::onChannelDataRecv(const mesh::GroupChannel &ch,mesh::Packet *p,uint16_t type,const uint8_t *data,size_t len){
        if(len>binary_payload_max||(!data&&len)||!type)return;
        BinaryRecord r{};owner_.channel_id(ch,r.channel);r.text_before_id=owner_.inbox_.latest_received_id();
        r.type=type;r.length=uint8_t(len);r.path_len=p->isRouteFlood()?uint8_t(p->path_len):0xff;
        r.snr_q4=data_signal(p->getSNR()*4);if(len)std::memcpy(r.payload,data,len);
        if(owner_.binary_.retain(r))++owner_.status_.binary_received;
    }
    esp_err_t NativeEngine::send_data(const uint8_t *p,size_t n){
        DataCommand d{};if(!parse_data_command(p,n,d))return ESP_ERR_INVALID_ARG;
        if(!radio_.status().available || !safe_tuning())return ESP_ERR_INVALID_STATE;
        const auto e=queue_data_packet(*chat_,pool_,d);
        if(e==ESP_OK){++status_.data_tx_queued;next_service_us_=esp_timer_get_time();}return e;
    }
    bool NativeEngine::data_stats(CompanionDataStats &out)const{
        out={};if(!chat_||!status_.initialized)return false;
        out.error_flags=chat_->error_flags();out.outbound=uint8_t(pool_.getOutboundTotal());
        out.sent_flood=chat_->getNumSentFlood();out.sent_direct=chat_->getNumSentDirect();
        out.recv_flood=chat_->getNumRecvFlood();out.recv_direct=chat_->getNumRecvDirect();return true;
    }
}
