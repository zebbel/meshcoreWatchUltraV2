#include "EngineInternal.h"
#include "CliPacket.h"
#include "MessageValidation.h"
#include "NativeCli.h"
#include <cstdio>
namespace meshcore::engine {
    using namespace internal;
    void NativeEngine::Chat::onAckRecv(mesh::Packet *p,uint32_t crc){
        begin_contact_mutation(owner_.received_utc_);
        BaseChatMesh::onAckRecv(p,crc);
        end_contact_mutation();
    }
    ContactInfo *NativeEngine::Chat::processAck(const uint8_t *data){
        uint32_t token=0;std::memcpy(&token,data,4);uint8_t key[32]{};
        if(!owner_.tracker_.acknowledge(token,ack_peer_,esp_timer_get_time(),owner_.inbox_,key)){
            if(token)for(auto &c:owner_.connections_)if(c.interval_ms&&!c.packet&&c.ack==token&&(!ack_peer_||!std::memcmp(c.key,ack_peer_,32))){
                const auto now=esp_timer_get_time();if(now>=c.expires)return nullptr;
                auto *peer=lookupContactByPubKey(c.key,32);if(!peer||peer->type==ADV_TYPE_NONE)return nullptr;
                c.touch(now);++owner_.status_.keepalives_acked;return peer;
            }
            return nullptr;
        }
        ++owner_.status_.acks_matched;
        owner_.touch_connection(key,esp_timer_get_time());
        auto *contact=lookupContactByPubKey(key,32);
        return contact && contact->type!=ADV_TYPE_NONE?contact:nullptr;
    }
    void NativeEngine::Chat::onMessageRecv(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const char *text){owner_.record_receive(c,p,stamp,text,nullptr);}
    void NativeEngine::Chat::onCommandDataRecv(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const char *text){owner_.record_cli(c,p,stamp,TXT_TYPE_CLI_DATA,text);}
    void NativeEngine::Chat::onCLICommandRecv(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const char *text,char *reply){
        if(reply)*reply=0;
        if(!reply||!c.isRemoteCLIAllowed()){owner_.record_cli(c,p,stamp,TXT_TYPE_CLI_COMMAND,text);return;}
        // v1.19.0 reserves 169 bytes: five metadata bytes, up to three
        // reflected prefix bytes, 160 text bytes and a NUL. Keep the
        // callback bounded to the actual workspace, including the NUL.
        // This callback runs with the dataset lock held: no I/O, no owner
        // dispatch recursion. Only the name may be modified remotely.
        owner_.touch_connection(c.id.pub_key,esp_timer_get_time());
        if(!cli::safe_input(text,std::strlen(text))){std::snprintf(reply,cli_text_max+1,"Error, invalid command");return;}
        cli::Context ctx{owner_.store_.settings()};ctx.remote=true;ctx.timezone_quarters=owner_.cli_timezone_quarters_;ctx.user=&owner_;
        ctx.apply=[](void *user,const NodeSettings &settings){auto &e=*static_cast<NativeEngine*>(user);return e.store_.set_settings(settings,esp_timer_get_time());};
        // Native CLI reflects the same optional three-byte prefix as upstream.
        const char *command=text;while(*command==' ')++command;
        const bool reflected=std::strlen(command)>4 && command[2]=='|';
        const size_t cap=(reflected?cli_text_max:cli_command_text_max)+1;
        const size_t n=cli::run(ctx,text,reply,cap);
        // Do not emit malformed UTF-8 if a legacy stored name or a bounded
        // formatter produces invalid/truncated text. Preserve a safe reply.
        if(n && !valid_outgoing_text(reply,n,cap-1)){
            const size_t offset=reflected?cli_reflected_prefix_max:0;
            if(reflected)std::memcpy(reply,command,offset);
            std::snprintf(reply+offset,cap-offset,"Error, invalid reply text");
        }
    }
    void NativeEngine::Chat::onSignedMessageRecv(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const uint8_t *prefix,const char *text){owner_.record_receive(c,p,stamp,text,prefix);}
    void NativeEngine::Chat::onChannelMessageRecv(const mesh::GroupChannel &c,mesh::Packet *p,uint32_t stamp,const char *text){owner_.record_channel(c,p,stamp,text);}
    void NativeEngine::set_receive_metadata(MessageRecord &r,const mesh::Packet *p){
        r.local_us=esp_timer_get_time();r.local_utc=received_utc_;r.snr_db=p->getSNR();r.rssi_dbm=received_rssi_;
        r.path_len=p->isRouteFlood()?p->path_len:0xff;
        if(r.path_len!=0xff && mesh::Packet::isValidPathLen(r.path_len))std::memcpy(r.path,p->path,p->getPathByteLen());
    }
    void NativeEngine::retain_receive(const MessageRecord &r){
        bool inserted=false;inbox_.retain(r,inserted);
        if(inserted)++status_.messages_received;else ++status_.message_duplicates;
    }
    void NativeEngine::record_cli(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,uint8_t type,const char *text){
        if(capture_cli(cli_,c,*p,stamp,type,text,inbox_.latest_received_id(),binary_.sequence())){
            ++status_.cli_received;touch_connection(c.id.pub_key,esp_timer_get_time());
        }
    }
    void NativeEngine::record_receive(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const char *text,const uint8_t *prefix){
        MessageRecord r{};r.kind=prefix?MessageKind::signed_direct:MessageKind::direct;
        std::memcpy(r.conversation,c.id.pub_key,32);if(prefix)std::memcpy(r.signed_sender_prefix,prefix,4);
        copy_text(r.conversation_name,sizeof(r.conversation_name),c.name);copy_text(r.sender_name,sizeof(r.sender_name),c.name);
        copy_text(r.text,sizeof(r.text),text);r.sender_timestamp=stamp;set_receive_metadata(r,p);
        retain_receive(r);touch_connection(c.id.pub_key,esp_timer_get_time());store_.contacts_changed(esp_timer_get_time());
    }
    void NativeEngine::record_channel(const mesh::GroupChannel &c,mesh::Packet *p,uint32_t stamp,const char *text){
        MessageRecord r{};r.kind=MessageKind::channel;channel_id(c,r.conversation);
        // Use the first configured slot with this PSK, as upstream does.
        ChannelDetails details{};const int idx=chat_->findChannelIdx(c);
        if(idx>=0 && chat_->getChannel(idx,details))copy_text(r.conversation_name,sizeof(r.conversation_name),details.name);
        meshcore_port::crypto::wipe(&details,sizeof(details));
        copy_text(r.text,sizeof(r.text),text);if(const char *sep=std::strstr(text,": "))std::memcpy(r.sender_name,text,std::min<size_t>(31,sep-text));
        r.sender_timestamp=stamp;set_receive_metadata(r,p);
        if(lock_)lock_();
        retain_receive(r);
        if(publish_unlock_)publish_unlock_();
    }
    void NativeEngine::Chat::logTx(mesh::Packet *p,int){owner_.terminal(p,true);}
    void NativeEngine::Chat::logTxFail(mesh::Packet *p,int){owner_.terminal(p,false);}
    void NativeEngine::terminal(mesh::Packet *p,bool success){
        if(advanced_.packet==p){advanced_.packet=nullptr;if(!success){advanced_.clear();++status_.advanced_tx_failed;}}
        for(auto &c:connections_)if(c.packet==p){c.packet=nullptr;if(!success)c.ack=0;}
        if(p->getPayloadType()==PAYLOAD_TYPE_ADVERT){if(success)++status_.adverts_sent;else ++status_.adverts_failed;}
        if(lock_)lock_();
        if(tracker_.terminal(p,success,esp_timer_get_time(),inbox_)){
            if(success)++status_.messages_sent;else ++status_.messages_failed;
        }
        if(publish_unlock_)publish_unlock_();
    }
    void NativeEngine::cancel_new_outbound(int prior_count){
        while(pool_.getOutboundTotal()>prior_count){
            auto *packet=pool_.removeOutboundByIdx(prior_count);if(!packet)break;
            chat_->releasePacket(packet);
        }
    }
    esp_err_t NativeEngine::send_private(const uint8_t prefix[6],uint32_t timestamp,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out){
        return send_private_impl(prefix,6,timestamp,attempt,text,len,session,false,out);
    }
    esp_err_t NativeEngine::send_local_text(const ConversationId &recipient,const char *text,size_t len,MessageSendResult &out){
        out={};
        if(!status_.messaging_ready || !chat_ || !radio_.status().available || !clock_.getCurrentTime())return ESP_ERR_INVALID_STATE;
        if(!valid_outgoing_text(text,len))return ESP_ERR_INVALID_ARG;
        bool nonzero=false;for(auto b:recipient.key)if(b){nonzero=true;break;}
        if(!nonzero)return ESP_ERR_INVALID_ARG;
        // Use the pinned native clock's unique timestamp convention (also used
        // for local CLI/request packets). Never invent a UTC when invalid.
        if(!recipient.channel){
            if(chat_->self_id.matches(recipient.key))return ESP_ERR_INVALID_ARG;
            return send_private_impl(recipient.key,32,0,0,text,len,0,true,out);
        }
        // Re-resolve against the authoritative current channel table. A stale
        // UI slot or cached projection must never send with a replacement key.
        // Duplicate aliases of the same key use the first configured slot.
        for(size_t slot=0;slot<storage_config::max_channels;++slot){
            ConversationId current{};
            if(channel_conversation(slot,current) && !std::memcmp(current.key,recipient.key,sizeof(current.key)))
                return send_channel_impl(slot,0,text,len,0,true,&out);
        }
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t NativeEngine::send_private_impl(const uint8_t *key,size_t key_len,uint32_t timestamp,uint8_t attempt,const char *text,size_t len,uint32_t session,bool local,MessageSendResult &out){
        out={};if(!status_.messaging_ready || !radio_.status().available)return ESP_ERR_INVALID_STATE;
        if(!key || (key_len!=6 && key_len!=32) || (!local && !timestamp) || attempt==0xff || !valid_outgoing_text(text,len,attempt>3?message_text_max-2:message_text_max) || !safe_tuning())return ESP_ERR_INVALID_ARG;
        const int64_t now=esp_timer_get_time();expire_messages(now);
        if(!tracker_.can_queue(true) || !pool_.getFreeCount())return ESP_ERR_NO_MEM;
        // BLE uses a six-byte prefix; local sends match the full key.
        // Never select the first of multiple matches.
        ContactRecord c{},matched{};unsigned matches=0;
        for(size_t i=0;i<contact_count();++i)if(read_contact(i,c) && !std::memcmp(c.public_key,key,key_len)){matched=c;++matches;}
        if(matches!=1)return matches?ESP_ERR_INVALID_ARG:ESP_ERR_NOT_FOUND;
        if(chat_->self_id.matches(matched.public_key))return ESP_ERR_INVALID_ARG;
        auto *peer=chat_->lookupContactByPubKey(matched.public_key,32);
        if(!peer || peer->type==ADV_TYPE_NONE)return ESP_ERR_NOT_FOUND;
        // Allocate a unique timestamp only after basic recipient and capacity
        // validation, so invalid requests do not advance the native clock.
        if(local){
            if(!clock_.getCurrentTime())return ESP_ERR_INVALID_STATE;
            timestamp=clock_.getCurrentTimeUnique();if(!timestamp)return ESP_ERR_INVALID_STATE;
        }
        MessageRecord r{};r.outgoing=true;r.watch_read=true;r.companion_synced=true;r.watch_originated=local;
        std::memcpy(r.conversation,matched.public_key,32);copy_text(r.conversation_name,sizeof(r.conversation_name),matched.name);
        copy_text(r.sender_name,sizeof(r.sender_name),store_.settings().node_name);std::memcpy(r.text,text,len);
        r.sender_timestamp=timestamp;r.local_utc=clock_.getCurrentTime();r.local_us=now;
        r.path_len=matched.out_path_len;if(r.path_len!=0xff)std::memcpy(r.path,matched.out_path,64);
        const auto *existing=inbox_.equivalent(r);const uint64_t same=existing?existing->id:0;
        // Upstream appends one new outbound packet synchronously, with no
        // dispatcher pass or I/O between composition and binding its stable ID.
        const int before=pool_.getOutboundTotal();uint32_t token=0,timeout=0;
        if(lock_)lock_();
        local_text_scope_=local;
        const int sent=chat_->sendMessage(*peer,timestamp,attempt,r.text,token,timeout);
        local_text_scope_=false;
        if(publish_unlock_)publish_unlock_();
        if(sent==MSG_SEND_FAILED || pool_.getOutboundTotal()!=before+1){cancel_new_outbound(before);return ESP_ERR_NO_MEM;}
        auto *packet=pool_.getOutboundByIdx(before);
        if(!packet)return ESP_ERR_INVALID_STATE;
        bool keepalive_conflict=false;for(const auto &c:connections_)if(c.interval_ms&&c.ack==token)keepalive_conflict=true;
        if(!token || keepalive_conflict || packet->getRawLength()>MAX_TRANS_UNIT || tracker_.token_conflict(token,same)){
            chat_->releasePacket(pool_.removeOutboundByIdx(before));return ESP_ERR_INVALID_STATE;
        }
        if(lock_)lock_();
        bool inserted=false;auto &record=inbox_.retain(r,inserted);
        if(!tracker_.queued(record,packet,true,token,timeout,session,now)){
            cancel_new_outbound(before);if(record.delivery!=MessageDelivery::acknowledged)record.delivery=MessageDelivery::failed;
            inbox_.changed();if(publish_unlock_)publish_unlock_();return ESP_ERR_INVALID_STATE;
        }
        out={sent==MSG_SEND_SENT_FLOOD,token,timeout,record.id};inbox_.changed();
        if(publish_unlock_)publish_unlock_();
        ++status_.messages_queued;next_service_us_=now;return ESP_OK;
    }
    esp_err_t NativeEngine::send_cli(const uint8_t prefix[6],uint8_t type,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out){
        out={};(void)session;
        if(!status_.messaging_ready||!radio_.status().available||!clock_.getCurrentTime())return ESP_ERR_INVALID_STATE;
        if(!prefix||!cli_type(type)||!valid_outgoing_text(text,len)||!safe_tuning())return ESP_ERR_INVALID_ARG;
        if(!pool_.getFreeCount())return ESP_ERR_NO_MEM;
        ContactRecord c{},matched{};unsigned matches=0;
        for(size_t i=0;i<contact_count();++i)if(read_contact(i,c)&&!std::memcmp(c.public_key,prefix,6)){matched=c;++matches;}
        if(matches!=1)return matches?ESP_ERR_INVALID_ARG:ESP_ERR_NOT_FOUND;
        auto *peer=chat_->lookupContactByPubKey(matched.public_key,32);
        if(!peer||peer->type==ADV_TYPE_NONE||chat_->self_id.matches(matched.public_key))return ESP_ERR_NOT_FOUND;
        const auto stamp=clock_.getCurrentTimeUnique();
        if(lock_)lock_();
        const auto e=queue_cli_packet(*chat_,pool_,*peer,stamp,type,attempt,text,len,out);
        if(publish_unlock_)publish_unlock_();
        if(e==ESP_OK){++status_.cli_queued;next_service_us_=esp_timer_get_time();}
        return e;
    }
    esp_err_t NativeEngine::send_channel(size_t index,uint32_t timestamp,const char *text,size_t len,uint32_t session){
        return send_channel_impl(index,timestamp,text,len,session,false,nullptr);
    }
    esp_err_t NativeEngine::send_channel_impl(size_t index,uint32_t timestamp,const char *text,size_t len,uint32_t session,bool local,MessageSendResult *out){
        if(out)*out={};
        if(!status_.messaging_ready || !radio_.status().available)return ESP_ERR_INVALID_STATE;
        const auto &s=store_.settings();const size_t prefix=std::strlen(s.node_name)+2;
        if(index>=storage_config::max_channels || (!local && !timestamp) || prefix>=message_text_max || (prefix>2 && !valid_outgoing_text(s.node_name,prefix-2,31)) || !valid_outgoing_text(text,len,message_text_max-prefix) || !safe_tuning())return ESP_ERR_INVALID_ARG;
        if(!tracker_.can_queue(false) || !pool_.getFreeCount())return ESP_ERR_NO_MEM;
        ChannelDetails ch{};if(!chat_->getChannel(int(index),ch) || !ch.name[0]){meshcore_port::crypto::wipe(&ch,sizeof(ch));return ESP_ERR_NOT_FOUND;}
        if(local){
            if(!clock_.getCurrentTime() || !(timestamp=clock_.getCurrentTimeUnique())){
                meshcore_port::crypto::wipe(&ch,sizeof(ch));return ESP_ERR_INVALID_STATE;
            }
        }
        MessageRecord r{};r.kind=MessageKind::channel;r.outgoing=true;r.watch_read=true;r.companion_synced=true;r.watch_originated=local;
        channel_id(ch.channel,r.conversation);
        copy_text(r.conversation_name,sizeof(r.conversation_name),ch.name);
        copy_text(r.sender_name,sizeof(r.sender_name),s.node_name);
        std::memcpy(r.text,s.node_name,prefix-2);std::memcpy(r.text+prefix-2,": ",2);std::memcpy(r.text+prefix,text,len);
        r.sender_timestamp=timestamp;r.local_utc=clock_.getCurrentTime();r.local_us=esp_timer_get_time();
        const int before=pool_.getOutboundTotal();
        local_text_scope_=local;
        const bool ok=chat_->sendGroupMessage(timestamp,ch.channel,s.node_name,text,int(len));
        local_text_scope_=false;
        meshcore_port::crypto::wipe(&ch,sizeof(ch));
        if(!ok || pool_.getOutboundTotal()!=before+1){cancel_new_outbound(before);return ESP_ERR_NO_MEM;}
        auto *packet=pool_.getOutboundByIdx(before);if(!packet)return ESP_ERR_INVALID_STATE;
        if(packet->getRawLength()>MAX_TRANS_UNIT){chat_->releasePacket(pool_.removeOutboundByIdx(before));return ESP_ERR_INVALID_SIZE;}
        if(lock_)lock_();
        bool inserted=false;auto &record=inbox_.retain(r,inserted);
        if(!tracker_.queued(record,packet,false,0,0,session,r.local_us)){
            cancel_new_outbound(before);if(record.delivery!=MessageDelivery::acknowledged)record.delivery=MessageDelivery::failed;
            inbox_.changed();if(publish_unlock_)publish_unlock_();return ESP_ERR_INVALID_STATE;
        }
        if(out)*out={packet->isRouteFlood(),0,0,record.id};
        inbox_.changed();if(publish_unlock_)publish_unlock_();
        ++status_.messages_queued;next_service_us_=r.local_us;return ESP_OK;
    }
    void NativeEngine::expire_messages(int64_t now){
        const auto ack=tracker_.deadline(), expiry=inbox_.deadline();
        if((ack<0 || now<ack) && (expiry<0 || now<expiry))return;
        if(lock_)lock_();
        status_.ack_timeouts+=tracker_.expire(now,inbox_);
        inbox_.expire(now);
        if(publish_unlock_)publish_unlock_();
    }
}
