#include "EngineInternal.h"
#include <cmath>
#include "AdvancedFrames.h"
#include "MessageValidation.h"
#include "ReceiveDelay.h"
namespace meshcore::engine {
    using namespace internal;
    int NativeEngine::RadioView::recvRaw(uint8_t *bytes,int size){
        const int length=radio_.recvRaw(bytes,size);
        if(length<=0 || length>size || length>MAX_TRANS_UNIT)return 0;
        // Upstream raw log includes packets that subsequently fail validation.
        push_.push(0x88,getLastSNR(),getLastRSSI(),0xff,bytes,size_t(length));
        if(!valid_envelope(bytes,length)){++status_.malformed_rx;return 0;}
        return length;
    }
    bool NativeEngine::RadioView::startSendRaw(const uint8_t *bytes,int size){
        // Explicit command 65 can supply any structurally valid v1 packet,
        // including reserved payload types. Ordinary construction stays upstream.
        if(!valid_envelope(bytes,size)){++status_.blocked_tx;return false;}
        const uint8_t type=(bytes[0]>>PH_TYPE_SHIFT)&0x0f;
        if(type!=PAYLOAD_TYPE_ADVERT && !status_.messaging_ready){++status_.blocked_tx;return false;}
        return radio_.startSendRaw(bytes,size); // native final CAD gate remains mandatory
    }
    float NativeEngine::RadioView::getLastSNR() const {
        const float snr=radio_.getLastSNR();
        return std::isfinite(snr)?std::max(-32.f,std::min(31.75f,snr)):0.f;
    }
    void NativeEngine::Chat::logRx(mesh::Packet *packet,int,float){
        owner_.pool_.record_signal(packet,owner_.radio_view_.getLastRSSI(),owner_.radio_view_.getLastSNR());
    }
    int NativeEngine::Chat::calcRxDelay(float score,uint32_t airtime) const {
        return receive_delay(owner_.store_.settings().rx_delay_milli,score,airtime);
    }
    mesh::DispatcherAction NativeEngine::Chat::onRecvPacket(mesh::Packet *packet){
        const auto signal=owner_.pool_.receive_signal(packet);
        owner_.received_rssi_=signal.valid?signal.rssi:owner_.radio_view_.getLastRSSI();
        owner_.received_snr_=signal.valid?signal.snr:packet->getSNR();
        ++owner_.status_.valid_rx;
        const auto type=packet->getPayloadType();
        if(!supported_type(type)){
            if(getTables()->wasSeen(packet))++owner_.status_.duplicate_rx;
            else getTables()->markSeen(packet);
            return ACTION_RELEASE;
        }
        if(type==PAYLOAD_TYPE_ADVERT){
            if(packet->payload_len<=advert_prefix || packet->payload_len>advert_prefix+MAX_ADVERT_DATA_SIZE ||
                !advert_data_valid(packet->payload+advert_prefix,packet->payload_len-advert_prefix)){
                ++owner_.status_.malformed_rx;return ACTION_RELEASE;
            }
        }else{
            if(!owner_.status_.messaging_ready)return ACTION_RELEASE;
            // Companion answers known-peer telemetry, never inbound anonymous requests.
            if(type==PAYLOAD_TYPE_ANON_REQ)return ACTION_RELEASE;
            if(type==PAYLOAD_TYPE_TRACE){
                if(!packet->isRouteDirect()||packet->payload_len<=9||packet->path_len>=64)return ACTION_RELEASE;
                const size_t step=size_t(1)<<(packet->payload[8]&3);
                if((packet->payload_len-9)%step || packet->path_len!=(packet->payload_len-9)/step)return ACTION_RELEASE;
            }
            // Check encrypted lengths before the upstream decoder sees them.
            if(type==PAYLOAD_TYPE_TXT_MSG || type==PAYLOAD_TYPE_PATH || type==PAYLOAD_TYPE_GRP_TXT || type==PAYLOAD_TYPE_GRP_DATA || type==PAYLOAD_TYPE_RESPONSE || type==PAYLOAD_TYPE_REQ){
                const size_t prefix=(type==PAYLOAD_TYPE_GRP_TXT||type==PAYLOAD_TYPE_GRP_DATA)?1+CIPHER_MAC_SIZE:2+CIPHER_MAC_SIZE;
                if(packet->payload_len<=prefix || (packet->payload_len-prefix)%CIPHER_BLOCK_SIZE){
                    ++owner_.status_.malformed_rx;return ACTION_RELEASE;
                }
            }else if(type==PAYLOAD_TYPE_ACK && packet->payload_len<4){++owner_.status_.malformed_rx;return ACTION_RELEASE;}
            else if(type==PAYLOAD_TYPE_MULTIPART && (packet->payload_len<5 || (packet->payload[0]&0x0f)!=PAYLOAD_TYPE_ACK)){
                ++owner_.status_.messages_rejected;return ACTION_RELEASE;
            }
            // PATH's pinned upstream decoder reads its extra type before it
            // checks decrypted length. Authenticate and bound that layout first.
            if(type==PAYLOAD_TYPE_PATH && (!packet->isRouteDirect() || packet->getPathHashCount()==0) && !validate_encrypted_path(packet)){
                ++owner_.status_.messages_rejected;return ACTION_RELEASE;
            }
            owner_.received_utc_=owner_.clock_.getCurrentTime();
        }
        const auto before=owner_.tables_.getNumDirectDups()+owner_.tables_.getNumFloodDups();
        const auto accepted=owner_.status_.adverts_accepted;
        const auto result=mesh::Mesh::onRecvPacket(packet);
        const auto after=owner_.tables_.getNumDirectDups()+owner_.tables_.getNumFloodDups();
        if(after!=before)++owner_.status_.duplicate_rx;
        else if(type==PAYLOAD_TYPE_ADVERT && accepted==owner_.status_.adverts_accepted)++owner_.status_.adverts_rejected;
        return result;
    }
    int NativeEngine::Chat::searchPeersByHash(const uint8_t *hash){
        const int count=BaseChatMesh::searchPeersByHash(hash);
        std::memset(peer_valid_,0,sizeof(peer_valid_));std::memset(peer_keys_,0,sizeof(peer_keys_));
        // Mirror v1.19.0 ordering, including the all-zero public-key exclusion.
        // Populated transient slots still consume a candidate index even if unauthorized.
        // Reserved slots are valid only for the current transmitted anonymous request.
        ContactInfo c{};int match=0;
        for(int i=0;i<getTotalContactSlots() && match<count && match<MAX_SEARCH_RESULTS;++i){
            if(getContactByIdx(i,c) && !c.isEmptySlot() && c.id.isHashMatch(hash)){
                const bool permanent=c.type>=ADV_TYPE_CHAT&&c.type<=ADV_TYPE_SENSOR;
                const auto &pending=owner_.advanced_;
                const bool temporary=c.type==ADV_TYPE_NONE&&owner_.transient_.matches(c.id.pub_key)&&
                    pending.command==57&&pending.matches(c.id.pub_key,pending.tag,esp_timer_get_time());
                peer_valid_[match]=(permanent||temporary)&&!self_id.matches(c.id.pub_key);
                std::memcpy(peer_keys_[match],c.id.pub_key,32);++match;
            }
        }
        meshcore_port::crypto::wipe(&c,sizeof(c));
        // Fail closed if the mirrored candidate count ever diverges.
        if(match!=count){
            std::memset(peer_valid_,0,sizeof(peer_valid_));std::memset(peer_keys_,0,sizeof(peer_keys_));
            return 0;
        }
        return count;
    }
    void NativeEngine::Chat::getPeerSharedSecret(uint8_t *dest,int i){
        // Keep inactive reserved-slot keys out of the real ECDH operation. The callback
        // checks valid_peer again, even if a zero-secret MAC happened to match.
        if(!valid_peer(i)){std::memset(dest,0,PUB_KEY_SIZE);return;}
        if(owner_.lock_)owner_.lock_();
        BaseChatMesh::getPeerSharedSecret(dest,i);
        if(owner_.publish_unlock_)owner_.publish_unlock_();
    }
    bool NativeEngine::Chat::validate_encrypted_path(mesh::Packet *p){
        if(!self_id.isHashMatch(p->payload))return false;
        const int n=searchPeersByHash(p->payload+1);
        for(int i=0;i<n;++i){
            uint8_t secret[PUB_KEY_SIZE]{},data[MAX_PACKET_PAYLOAD]{};
            getPeerSharedSecret(secret,i);
            const int len=mesh::Utils::MACThenDecrypt(secret,data,p->payload+2,p->payload_len-2);
            meshcore_port::crypto::wipe(secret,sizeof(secret));
            const bool valid=len>0 && valid_peer(i) && valid_encrypted_path_data(data,size_t(len),PAYLOAD_TYPE_ACK,PAYLOAD_TYPE_RESPONSE);
            meshcore_port::crypto::wipe(data,sizeof(data));
            if(len>0)return valid; // same first successful MAC policy as upstream
        }
        return false;
    }
    void NativeEngine::Chat::begin_contact_mutation(uint32_t utc,const uint8_t *key){
        owner_.clock_.fixed_time=utc;
        owner_.clock_.use_fixed_time=true;
        if(owner_.lock_)owner_.lock_();
        // Never regress a contact's local revision time on invalid UTC or a
        // backwards clock correction. The inbox retains the actual UTC separately.
        if(key){if(auto *c=lookupContactByPubKey(key,32))owner_.clock_.fixed_time=std::max(utc,c->lastmod);}
    }
    void NativeEngine::Chat::end_contact_mutation(){
        if(owner_.publish_unlock_)owner_.publish_unlock_();
        owner_.clock_.use_fixed_time=false;
    }
    void NativeEngine::Chat::onPeerDataRecv(mesh::Packet *p,uint8_t type,int sender,const uint8_t *secret,uint8_t *data,size_t len){
        if(type==PAYLOAD_TYPE_REQ){
            // Authentication is upstream MAC verification; only an active permanent
            // peer may request telemetry. No dataset lock across hardware sampling.
            if(!valid_peer(sender)||!data||len<6||len>MAX_PACKET_PAYLOAD||!owner_.safe_tuning()||
                !telemetry::request_valid(data+4,len-4))return;
            const auto *c=lookupContactByPubKey(peer_keys_[sender],32);
            if(!c||c->type==ADV_TYPE_NONE||!owner_.read_telemetry_)return;
            BaseChatMesh::onPeerDataRecv(p,type,sender,secret,data,len);
            return;
        }
        if(type==PAYLOAD_TYPE_RESPONSE){
            if(!valid_peer(sender)||len<5||len>MAX_PACKET_PAYLOAD||!owner_.safe_tuning())return;
            const auto *c=lookupContactByPubKey(peer_keys_[sender],32);
            if(!c)return;
            if(c->type==ADV_TYPE_NONE){
                if(owner_.transient_response_allowed(c->id.pub_key,native_wire::get32(data),esp_timer_get_time()))
                    owner_.advanced_response(*c,data,len);
            }else if(owner_.advanced_.command!=52&&owner_.advanced_.matches(c->id.pub_key,native_wire::get32(data),esp_timer_get_time())){
                begin_contact_mutation(owner_.received_utc_,c->id.pub_key);
                BaseChatMesh::onPeerDataRecv(p,type,sender,secret,data,len);
                end_contact_mutation();
            }else owner_.advanced_response(*c,data,len);
            return;
        }
        if(type!=PAYLOAD_TYPE_TXT_MSG || !data || !valid_peer(sender) || len<=5 || len>MAX_PACKET_PAYLOAD){++owner_.status_.messages_rejected;return;}
        const auto *peer=lookupContactByPubKey(peer_keys_[sender],32);
        if(!peer||peer->type==ADV_TYPE_NONE){++owner_.status_.messages_rejected;return;}
        const auto flags=data[4]>>2;
        const size_t prefix=(flags==TXT_TYPE_PLAIN||cli_type(flags))?5:flags==TXT_TYPE_SIGNED_PLAIN?9:0;
        const size_t text_limit=flags==TXT_TYPE_CLI_DATA?cli_text_max:message_text_max;
        if(!prefix || !valid_message_text(data,len,prefix,text_limit,true) || !owner_.safe_tuning()){++owner_.status_.messages_rejected;return;}
        // Upstream BaseChatMesh terminates text and accesses the optional extended
        // attempt byte. Supply zeroed tail storage even for exactly full blocks.
        uint8_t checked[MAX_PACKET_PAYLOAD+2]{};std::memcpy(checked,data,len);
        begin_contact_mutation(owner_.received_utc_,peer_keys_[sender]);
        // The callback retains into the preallocated ring unconditionally,
        // including deduplicated retries, BEFORE upstream creates any ACK/PATH.
        BaseChatMesh::onPeerDataRecv(p,type,sender,secret,checked,len);
        end_contact_mutation();meshcore_port::crypto::wipe(checked,sizeof(checked));
    }
    bool NativeEngine::Chat::onPeerPathRecv(mesh::Packet *p,int sender,const uint8_t *secret,uint8_t *path,uint8_t len,uint8_t extra_type,uint8_t *extra,uint8_t extra_len){
        if(!valid_peer(sender) || !mesh::Packet::isValidPathLen(len) || (extra_type!=0 && extra_type!=PAYLOAD_TYPE_ACK && extra_type!=PAYLOAD_TYPE_RESPONSE) ||
            ((extra_type==PAYLOAD_TYPE_ACK||extra_type==PAYLOAD_TYPE_RESPONSE) && extra_len<4) || !owner_.safe_tuning()){++owner_.status_.messages_rejected;return false;}
        const auto *peer=lookupContactByPubKey(peer_keys_[sender],32);if(!peer)return false;
        if(peer->type==ADV_TYPE_NONE){
            if(extra_type==PAYLOAD_TYPE_RESPONSE&&extra_len>4&&owner_.transient_response_allowed(peer->id.pub_key,native_wire::get32(extra),esp_timer_get_time()))
                owner_.advanced_response(*peer,extra,extra_len);
            return false; // no permanent route mutation or reciprocal traffic
        }
        if(extra_type==PAYLOAD_TYPE_RESPONSE){
            if(extra_len<=4)return false;
            if(!owner_.advanced_.matches(peer->id.pub_key,native_wire::get32(extra),esp_timer_get_time())){
                owner_.advanced_response(*peer,extra,extra_len);return false;
            }
        }
        return BaseChatMesh::onPeerPathRecv(p,sender,secret,path,len,extra_type,extra,extra_len);
    }
    bool NativeEngine::Chat::onContactPathRecv(ContactInfo &from,uint8_t *in_path,uint8_t in_len,uint8_t *out_path,uint8_t out_len,uint8_t extra_type,uint8_t *extra,uint8_t extra_len){
        // Upstream discovery returns both routes without changing the saved route.
        if(extra_type==PAYLOAD_TYPE_RESPONSE&&extra_len>4&&owner_.advanced_.command==52&&
            owner_.advanced_.matches(from.id.pub_key,native_wire::get32(extra),esp_timer_get_time())){
            if(!mesh::Packet::isValidPathLen(in_len)||!mesh::Packet::isValidPathLen(out_len))return false;
            if(encode_discovered_path(owner_.advanced_.session,from.id.pub_key,out_len,out_path,in_len,in_path,owner_.advanced_result_)){std::memcpy(owner_.advanced_result_peer_,from.id.pub_key,32);owner_.advanced_.clear();++owner_.status_.advanced_completed;}
            return false;
        }
        begin_contact_mutation(owner_.received_utc_,from.id.pub_key);
        ack_peer_=from.id.pub_key;
        const bool ok=BaseChatMesh::onContactPathRecv(from,in_path,in_len,out_path,out_len,extra_type,extra,extra_len);
        ack_peer_=nullptr;end_contact_mutation();return ok;
    }
    uint8_t NativeEngine::Chat::onContactRequest(const ContactInfo &c,uint32_t stamp,const uint8_t *data,uint8_t len,uint8_t *reply){
        if(c.type==ADV_TYPE_NONE||!owner_.read_telemetry_)return 0;
        const auto settings=owner_.store_.settings();
        return telemetry::reply(settings,c.flags,stamp,data,len,reply,telemetry::max_response,
            [this,&settings](uint8_t allowed){return owner_.read_telemetry_(settings,allowed);});
    }
    void NativeEngine::Chat::onContactResponse(const ContactInfo &c,const uint8_t *data,uint8_t len){owner_.advanced_response(c,data,len);}
}
