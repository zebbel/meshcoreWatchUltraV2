#include "EngineInternal.h"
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
        // Upstream reply workspace is 166 bytes minus five metadata bytes.
        // This callback runs with the dataset lock held: no I/O, no owner
        // dispatch recursion. Only the name may be modified remotely.
        owner_.touch_connection(c.id.pub_key,esp_timer_get_time());
        if(!cli::safe_input(text,std::strlen(text))){std::snprintf(reply,161,"Error, invalid command");return;}
        cli::Context ctx{owner_.store_.settings()};ctx.remote=true;ctx.timezone=owner_.cli_timezone_;ctx.user=&owner_;
        ctx.apply=[](void *user,const NodeSettings &settings){auto &e=*static_cast<NativeEngine*>(user);return e.store_.set_settings(settings,esp_timer_get_time());};
        cli::run(ctx,text,reply,161);
    }
    void NativeEngine::Chat::onSignedMessageRecv(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const uint8_t *prefix,const char *text){owner_.record_receive(c,p,stamp,text,prefix);}
    void NativeEngine::Chat::onChannelMessageRecv(const mesh::GroupChannel &c,mesh::Packet *p,uint32_t stamp,const char *text){owner_.record_channel(c,p,stamp,text);}
    void NativeEngine::set_receive_metadata(MessageRecord &r,const mesh::Packet *p){
        r.local_us=esp_timer_get_time();r.local_utc=received_utc_;r.snr_db=p->getSNR();r.rssi_dbm=received_rssi_;
        r.path_len=p->isRouteFlood()?p->path_len:0xff;
        if(r.path_len!=0xff && mesh::Packet::isValidPathLen(r.path_len))std::memcpy(r.path,p->path,p->getPathByteLen());
    }
    void NativeEngine::retain_receive(const MessageRecord &r){
        bool inserted=false;auto &record=inbox_.retain(r,inserted);
#ifdef MESHCORE_VERIFY_LIVE_SYNC
        if(radio_view_.fixture_active && inserted)fixture_received_id_=record.id;
#else
        (void)record;
#endif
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
        out={};if(!status_.messaging_ready || !radio_.status().available)return ESP_ERR_INVALID_STATE;
        if(!prefix || !timestamp || !valid_outgoing_text(text,len,attempt>3?message_text_max-2:message_text_max) || !safe_tuning())return ESP_ERR_INVALID_ARG;
        const int64_t now=esp_timer_get_time();expire_messages(now);
        if(!tracker_.can_queue(true) || !pool_.getFreeCount())return ESP_ERR_NO_MEM;
        // Companion uses a six-byte prefix. Reject ambiguous prefixes instead
        // of silently sending private text to the first matching contact.
        ContactRecord c{},matched{};unsigned matches=0;
        for(size_t i=0;i<contact_count();++i)if(read_contact(i,c) && !std::memcmp(c.public_key,prefix,6)){matched=c;++matches;}
        if(matches!=1)return matches?ESP_ERR_INVALID_ARG:ESP_ERR_NOT_FOUND;
        if(chat_->self_id.matches(matched.public_key))return ESP_ERR_INVALID_ARG;
        auto *peer=chat_->lookupContactByPubKey(matched.public_key,32);
        if(!peer || peer->type==ADV_TYPE_NONE)return ESP_ERR_NOT_FOUND;
        MessageRecord r{};r.outgoing=true;r.watch_read=true;r.companion_synced=true;
        std::memcpy(r.conversation,matched.public_key,32);copy_text(r.conversation_name,sizeof(r.conversation_name),matched.name);
        copy_text(r.sender_name,sizeof(r.sender_name),store_.settings().node_name);std::memcpy(r.text,text,len);
        r.sender_timestamp=timestamp;r.local_utc=clock_.getCurrentTime();r.local_us=now;
        r.path_len=matched.out_path_len;if(r.path_len!=0xff)std::memcpy(r.path,matched.out_path,64);
        const auto *existing=inbox_.equivalent(r);const uint64_t same=existing?existing->id:0;
        // Upstream appends one new outbound packet synchronously, with no
        // dispatcher pass or I/O between composition and binding its stable ID.
        const int before=pool_.getOutboundTotal();uint32_t token=0,timeout=0;
        if(lock_)lock_();
        const int sent=chat_->sendMessage(*peer,timestamp,attempt,r.text,token,timeout);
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
        if(!status_.messaging_ready || !radio_.status().available)return ESP_ERR_INVALID_STATE;
        const auto &s=store_.settings();const size_t prefix=std::strlen(s.node_name)+2;
        if(index>=storage_config::max_channels || !timestamp || prefix>=message_text_max || !valid_outgoing_text(text,len,message_text_max-prefix) || !safe_tuning())return ESP_ERR_INVALID_ARG;
        if(!tracker_.can_queue(false) || !pool_.getFreeCount())return ESP_ERR_NO_MEM;
        ChannelDetails ch{};if(!chat_->getChannel(int(index),ch) || !ch.name[0]){meshcore_port::crypto::wipe(&ch,sizeof(ch));return ESP_ERR_NOT_FOUND;}
        MessageRecord r{};r.kind=MessageKind::channel;r.outgoing=true;r.watch_read=true;r.companion_synced=true;
        channel_id(ch.channel,r.conversation);copy_text(r.conversation_name,sizeof(r.conversation_name),ch.name);copy_text(r.sender_name,sizeof(r.sender_name),s.node_name);
        std::memcpy(r.text,s.node_name,prefix-2);std::memcpy(r.text+prefix-2,": ",2);std::memcpy(r.text+prefix,text,len);
        r.sender_timestamp=timestamp;r.local_utc=clock_.getCurrentTime();r.local_us=esp_timer_get_time();
        const int before=pool_.getOutboundTotal();
        const bool ok=chat_->sendGroupMessage(timestamp,ch.channel,s.node_name,text,int(len));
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
#ifdef MESHCORE_VERIFY_LIVE_SYNC
    esp_err_t NativeEngine::inject_live_sync_test(uint8_t step,uint64_t &id){
        id=0;
        if(step<1 || step>3)return ESP_ERR_INVALID_ARG;
        if(!status_.messaging_ready || !chat_ || busy() || !radio_.status().available ||
            !radio_.isInRecvMode() || radio_.irq_pending())return ESP_ERR_INVALID_STATE;
        // Never change a channel or use a private PSK. Match the official Public key
        // in an existing configured slot (including a renamed Public channel).
        constexpr uint8_t public_key[32]={0x8b,0x33,0x87,0xe9,0xc5,0xcd,0xea,0x6a,0xc9,0xe5,0xed,0xba,0xa1,0x15,0xcd,0x72};
        ChannelDetails channel{};bool found=false;
        for(size_t i=0;i<storage_config::max_channels;++i){
            if(chat_->getChannel(int(i),channel) && channel.name[0] &&
                !std::memcmp(channel.channel.secret,public_key,sizeof(public_key))){found=true;break;}
        }
        if(!found){meshcore_port::crypto::wipe(&channel,sizeof(channel));return ESP_ERR_NOT_FOUND;}
        uint32_t timestamp=clock_.getCurrentTime(),nonce=0;
        if(!timestamp){meshcore_port::crypto::wipe(&channel,sizeof(channel));return ESP_ERR_INVALID_STATE;}
        rng_.random(reinterpret_cast<uint8_t *>(&nonce),sizeof(nonce));
        uint8_t plain[5+message_text_max+1]{};
        std::memcpy(plain,&timestamp,4); // ESP32 little endian, TXT_TYPE_PLAIN=0
        const int n=std::snprintf(reinterpret_cast<char *>(plain+5),sizeof(plain)-5,
            "MC465-Test: %s %08lx",step==1?"Connected 1":step==2?"Offline 2":"Offline 3",static_cast<unsigned long>(nonce));
        if(n<=0 || n>int(message_text_max)){meshcore_port::crypto::wipe(&channel,sizeof(channel));return ESP_ERR_INVALID_SIZE;}
        // Use the actual upstream encryption/MAC builder. Do not sendFlood(),
        // sendZeroHop() or mark the packet seen as a locally transmitted packet.
        auto *packet=chat_->createGroupDatagram(PAYLOAD_TYPE_GRP_TXT,channel.channel,plain,size_t(n)+5);
        meshcore_port::crypto::wipe(&channel,sizeof(channel));meshcore_port::crypto::wipe(plain,sizeof(plain));
        if(!packet)return ESP_ERR_NO_MEM;
        packet->header=uint8_t((PAYLOAD_TYPE_GRP_TXT<<PH_TYPE_SHIFT)|ROUTE_TYPE_FLOOD);
        packet->path_len=0;
        radio_view_.fixture_length=packet->writeTo(radio_view_.fixture_raw);
        pool_.free(packet);
        if(!valid_envelope(radio_view_.fixture_raw,radio_view_.fixture_length)){
            radio_view_.fixture_length=0;return ESP_ERR_INVALID_SIZE;
        }
        // Owner is idle and owns every packet. Run exactly one Dispatcher pass
        // with synthetic RX and TX disabled; normal RF resumes immediately.
        fixture_received_id_=0;radio_view_.fixture_active=true;
        const auto blocked=status_.blocked_tx;
        chat_->loop();
        const bool clean=!busy() && status_.blocked_tx==blocked;
        // Precondition was an entirely free pool and this pass consumed only
        // fixture RX. Fail closed if unexpected group processing queued TX.
        for(size_t i=0;i<PacketPool::capacity && pool_.getOutboundTotal()>0;++i){
            auto *unexpected=pool_.removeOutboundByIdx(0);if(!unexpected)break;
            pool_.free(unexpected);
        }
        radio_view_.fixture_active=false;radio_view_.fixture_length=0;
        meshcore_port::crypto::wipe(radio_view_.fixture_raw,sizeof(radio_view_.fixture_raw));
        id=fixture_received_id_;fixture_received_id_=0;
        return id && clean?ESP_OK:ESP_FAIL;
    }
#endif
}
