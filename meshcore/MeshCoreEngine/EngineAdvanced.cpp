#include "EngineInternal.h"
#include "AdvancedFrames.h"
namespace meshcore::engine {
    using namespace internal;
    AdvancedConnection *NativeEngine::connection(const uint8_t *key){
        for(auto &c:connections_)if(c.interval_ms && !std::memcmp(c.key,key,32))return &c;
        return nullptr;
    }
    void NativeEngine::cancel_queued(const void *packet){
        // A queued request can be cancelled; a Dispatcher-owned TX is never freed here.
        if(packet)for(int i=0;i<pool_.getOutboundTotal();++i){if(pool_.getOutboundByIdx(i)==packet){pool_.free(pool_.removeOutboundByIdx(i));break;}}
    }
    void NativeEngine::close_connection(AdvancedConnection &c){cancel_queued(c.packet);c={};}
    void NativeEngine::touch_connection(const uint8_t *key,int64_t now){
        if(auto *c=connection(key)){
            if(now>=c->expires){close_connection(*c);return;}
            cancel_queued(c->packet);c->touch(now);
        }
    }
    void NativeEngine::cancel_advanced(){if(advanced_.active())++status_.advanced_cancelled;cancel_queued(advanced_.packet);advanced_.clear();}
    bool NativeEngine::transient_response_allowed(const uint8_t *key,uint32_t tag,int64_t now)const{
        return transient_.response_allowed(advanced_,key,tag,now);
    }
    void NativeEngine::reap_transient(){
        // Never wipe a ContactInfo while upstream callbacks still hold it.
        if(chat_&&transient_.active()&&(!advanced_.active()||!transient_.matches(advanced_.key)))transient_.clear(*chat_);
    }
    void NativeEngine::advanced_session(bool ready,uint32_t session){
        scope_selection_.session(ready,session);data_push_.session(ready,session);
        if(advanced_.active()&&(!ready||advanced_.session!=session))cancel_advanced();
        if(advanced_result_.length&&(!ready||advanced_result_.session!=session))advanced_result_={};
        reap_transient();
        // Connection state is radio-side and can outlive a phone connection.
    }
    bool NativeEngine::unique_peer_prefix(const uint8_t *key) const {
        unsigned matches=0;bool exact=false;ContactRecord c{};
        for(size_t i=0;i<contact_count();++i)if(read_contact(i,c)&&!std::memcmp(key,c.public_key,6)){
            ++matches;if(!std::memcmp(key,c.public_key,32))exact=true;
        }
        return matches==1&&exact;
    }
    bool NativeEngine::pop_advanced(uint32_t session,AdvancedFrame &out){
        if(!advanced_result_.length)return false;
        const auto code=advanced_result_.bytes[0];
        if(advanced_result_.session!=session||((code==0x85||code==0x86||code==0x87||code==0x8b||code==0x8d)&&!unique_peer_prefix(advanced_result_peer_))){advanced_result_={};return false;}
        out=advanced_result_;advanced_result_={};return true;
    }
    int64_t NativeEngine::advanced_deadline()const{
        int64_t due=advanced_.active()?advanced_.deadline:-1;
        for(const auto &c:connections_)if(c.interval_ms){for(auto t:{c.ping,c.expires})if(t>=0&&(due<0||t<due))due=t;}
        return due;
    }
    void NativeEngine::service_advanced(int64_t now){
        if(advanced_.active() && now>=advanced_.deadline){cancel_queued(advanced_.packet);advanced_.clear();++status_.advanced_timeouts;}
        for(auto &c:connections_){
            if(!c.interval_ms)continue;
            auto *peer=chat_->lookupContactByPubKey(c.key,32);
            if(now>=c.expires||!peer||peer->type==ADV_TYPE_NONE){close_connection(c);continue;}
            if(now<c.ping)continue;
            // No fast idle polling or request backlog on an unavailable radio/path.
            // The upstream interval is also our retry interval, capped by expiry.
            c.ping=now+int64_t(c.interval_ms)*1000;
            if(c.packet || !radio_.status().available || peer->out_path_len==OUT_PATH_UNKNOWN || !safe_tuning() || !pool_.getFreeCount() || !clock_.getCurrentTime())continue;
            uint8_t data[9]{};native_wire::put32(data,clock_.getCurrentTimeUnique());data[4]=REQ_TYPE_KEEP_ALIVE;native_wire::put32(data+5,peer->sync_since);
            if(lock_)lock_();
            auto *packet=chat_->createDatagram(PAYLOAD_TYPE_REQ,peer->id,peer->getSharedSecret(chat_->self_id),data,sizeof(data));
            if(publish_unlock_)publish_unlock_();
            if(!packet)continue;
            uint32_t ack=0;mesh::Utils::sha256(reinterpret_cast<uint8_t *>(&ack),4,data,sizeof(data),chat_->self_id.pub_key,32);
            bool conflict=!ack||tracker_.token_conflict(ack,0);
            for(const auto &other:connections_)if(&other!=&c&&other.interval_ms&&other.ack==ack)conflict=true;
            if(conflict){pool_.free(packet);continue;}
            const int before=pool_.getOutboundTotal();chat_->sendDirect(packet,peer->out_path,peer->out_path_len);
            if(pool_.getOutboundTotal()!=before+1||packet->getRawLength()>MAX_TRANS_UNIT){cancel_new_outbound(before);continue;}
            c.ack=ack;c.packet=packet;++status_.keepalives_queued;
        }
    }
    esp_err_t NativeEngine::advanced_command(const uint8_t *p,size_t n,uint32_t session,bool pos,int32_t lat,int32_t lon,AdvancedFrame &out){
        out={};out.session=session;if(!p||!n||n>258)return ESP_ERR_INVALID_ARG;
        if(!chat_||!status_.messaging_ready)return ESP_ERR_INVALID_STATE;
        const uint8_t cmd=p[0];auto *o=out.bytes;
        auto ok=[&](){out.length=1;o[0]=0;return ESP_OK;};
        if(cmd==25||cmd==55||cmd==62||cmd==65){const auto e=send_data(p,n);return e==ESP_OK?ok():e;}
        if(cmd==54){const auto e=scope_selection_.select(p,n,session);return e==ESP_OK?ok():e;}
        if(cmd==18){const auto e=import_signed_advert(p+1,n-1);return e==ESP_OK?ok():e;}
        if(cmd==17){
            if(n!=1&&n!=33)return ESP_ERR_INVALID_ARG;
            o[0]=11;
            if(n==33 && !chat_->self_id.matches(p+1)){
                auto *peer=chat_->lookupContactByPubKey(p+1,32);if(!peer||peer->type==ADV_TYPE_NONE)return ESP_ERR_NOT_FOUND;
                const auto len=signed_adverts_.get(p+1,o+1,sizeof(out.bytes)-1);if(!len)return ESP_ERR_NOT_FOUND;out.length=uint16_t(len+1);return ESP_OK;
            }
            if(!clock_.getCurrentTime())return ESP_ERR_INVALID_STATE;
            const auto &s=store_.settings();
            if(s.share_position&&pos&&(lat<-90000000||lat>90000000||lon<-180000000||lon>180000000))return ESP_ERR_INVALID_ARG;
            auto *packet=s.share_position&&pos?chat_->createSelfAdvert(s.node_name,lat/1e6,lon/1e6):chat_->createSelfAdvert(s.node_name);
            if(!packet)return ESP_ERR_NO_MEM;
            packet->header=uint8_t((PAYLOAD_TYPE_ADVERT<<PH_TYPE_SHIFT)|ROUTE_TYPE_FLOOD);packet->path_len=0;
            out.length=uint16_t(packet->writeTo(o+1))+1;pool_.free(packet);return ESP_OK;
        }
        if(cmd==28||cmd==29){
            if(n!=33)return ESP_ERR_INVALID_ARG;
            auto *c=connection(p+1);
            if(cmd==29){if(c)close_connection(*c);if(advanced_.active()&&!std::memcmp(advanced_.key,p+1,32))cancel_advanced();return ok();}
            return c && esp_timer_get_time()<c->expires?ok():ESP_ERR_NOT_FOUND;
        }
        if(!radio_.status().available || !safe_tuning())return ESP_ERR_INVALID_STATE;
        if(cmd==16){
            if(n!=33)return ESP_ERR_INVALID_ARG;
            auto *peer=chat_->lookupContactByPubKey(p+1,32);if(!peer||peer->type==ADV_TYPE_NONE)return ESP_ERR_NOT_FOUND;
            uint8_t raw[200]{};const auto len=signed_adverts_.get(p+1,raw,sizeof(raw));if(!len)return ESP_ERR_NOT_FOUND;
            auto *packet=pool_.allocNew();if(!packet)return ESP_ERR_NO_MEM;
            if(!packet->readFrom(raw,uint8_t(len))){pool_.free(packet);return ESP_ERR_INVALID_STATE;}
            const int before=pool_.getOutboundTotal();uint16_t codes[2]{};chat_->sendZeroHop(packet,codes);
            if(pool_.getOutboundTotal()!=before+1){cancel_new_outbound(before);return ESP_ERR_NO_MEM;}
            ++status_.adverts_queued;next_service_us_=esp_timer_get_time();return ok();
        }
        const auto now=esp_timer_get_time();if(advanced_.active()&&now>=advanced_.deadline){cancel_queued(advanced_.packet);advanced_.clear();++status_.advanced_timeouts;}
        reap_transient();
        if(advanced_.active()||advanced_result_.length)return ESP_ERR_INVALID_STATE;
        if(!pool_.getFreeCount()||!clock_.getCurrentTime())return ESP_ERR_INVALID_STATE;
        const int before=pool_.getOutboundTotal();uint32_t tag=0,timeout=0,auth=0;int sent=MSG_SEND_FAILED;
        uint8_t key[32]{};
        if(cmd==36){
            if(n<=10||n-10>MAX_PACKET_PAYLOAD-9)return ESP_ERR_INVALID_ARG;
            const size_t path_len=n-10,step=size_t(1)<<(p[9]&3);
            if(path_len%step || path_len/step>=64 || path_len+(path_len/step)+13>sizeof(AdvancedFrame::bytes))return ESP_ERR_INVALID_ARG;
            tag=native_wire::get32(p+1);auth=native_wire::get32(p+5);
            auto *packet=chat_->createTrace(tag,auth,p[9]);if(!packet)return ESP_ERR_NO_MEM;
            chat_->sendDirect(packet,p+10,uint8_t(path_len));
            timeout=500+(6*radio_.getEstAirtimeFor(packet->getRawLength())+250)*(path_len/step+1);sent=MSG_SEND_SENT_DIRECT;
        }else{
            const size_t off=cmd==39?4:cmd==52?2:1;
            if(n<off+32 || (cmd==52&&(n!=34||p[1]!=0)))return ESP_ERR_INVALID_ARG;
            const size_t len=n-off-32;const auto *data=p+off+32;std::memcpy(key,p+off,32);
            if(!nonzero_peer_key(key)||chat_->self_id.matches(key))return ESP_ERR_INVALID_ARG;
            auto *peer=chat_->lookupContactByPubKey(key,32);
            if(cmd!=57&&(!peer||peer->type==ADV_TYPE_NONE))return ESP_ERR_NOT_FOUND;
            if(cmd==26 && (len>15||std::memchr(data,0,len)))return ESP_ERR_INVALID_ARG;
            if((cmd==27||cmd==39||cmd==52)&&len)return ESP_ERR_INVALID_ARG;
            if(cmd==50 && (!len||len>MAX_PACKET_PAYLOAD-16))return ESP_ERR_INVALID_ARG;
            if(cmd==57 && (!len||len>MAX_PACKET_PAYLOAD-1-PUB_KEY_SIZE-(CIPHER_BLOCK_SIZE-1)-4))return ESP_ERR_INVALID_ARG;
            if(cmd!=26&&cmd!=27&&cmd!=39&&cmd!=50&&cmd!=52&&cmd!=57)return ESP_ERR_NOT_SUPPORTED;
            // Phone login/status/telemetry replies contain only a six-byte peer prefix.
            if((cmd==26||cmd==27||cmd==39||cmd==52)&&!unique_peer_prefix(key))return ESP_ERR_INVALID_ARG;
            if(cmd==57&&(!peer||peer->type==ADV_TYPE_NONE)){
                if(peer)return ESP_ERR_INVALID_STATE;
                // Reject degenerate ECDH before exposing a transient slot.
                uint8_t secret[32]{};chat_->self_id.calcSharedSecret(secret,key);
                const bool valid=nonzero_peer_key(secret);meshcore_port::crypto::wipe(secret,sizeof(secret));
                if(!valid)return ESP_ERR_INVALID_ARG;
                peer=transient_.allocate(*chat_,key,clock_.getCurrentTime());if(!peer)return ESP_ERR_NO_MEM;
            }
            if(lock_)lock_();
            if(cmd==26){char password[16]{};std::memcpy(password,data,len);sent=chat_->sendLogin(*peer,password,timeout);meshcore_port::crypto::wipe(password,sizeof(password));tag=native_wire::get32(key);}
            else if(cmd==27||cmd==39)sent=chat_->sendRequest(*peer,uint8_t(cmd==27?REQ_TYPE_GET_STATUS:3),tag,timeout);
            else if(cmd==50)sent=chat_->sendRequest(*peer,data,uint8_t(len),tag,timeout);
            else if(cmd==57)sent=chat_->sendAnonReq(*peer,data,uint8_t(len),tag,timeout);
            else if(cmd==52){
                // Pinned upstream path discovery: flood telemetry request, base-only permission mask.
                uint8_t request[9]{3,0xfe};rng_.random(request+5,4);const auto saved=peer->out_path_len;peer->out_path_len=OUT_PATH_UNKNOWN;
                sent=chat_->sendRequest(*peer,request,sizeof(request),tag,timeout);peer->out_path_len=saved;
            }
            if(publish_unlock_)publish_unlock_();
        }
        if(sent==MSG_SEND_FAILED||pool_.getOutboundTotal()!=before+1){cancel_new_outbound(before);reap_transient();return ESP_ERR_NO_MEM;}
        auto *packet=pool_.getOutboundByIdx(before);
        if(!packet||packet->getRawLength()>MAX_TRANS_UNIT||!timeout){cancel_new_outbound(before);reap_transient();return ESP_ERR_INVALID_STATE;}
        advanced_.command=cmd;std::memcpy(advanced_.key,key,32);advanced_.session=session;advanced_.tag=tag;advanced_.auth=auth;
        if(cmd==36){advanced_.trace_flags=p[9];advanced_.trace_size=uint8_t(n-10);std::memcpy(advanced_.trace_path,p+10,n-10);}
        advanced_.deadline=now+int64_t(timeout)*1000;advanced_.packet=packet;next_service_us_=now;++status_.advanced_queued;
        o[0]=6;o[1]=sent==MSG_SEND_SENT_FLOOD;native_wire::put32(o+2,tag);native_wire::put32(o+6,timeout);out.length=10;return ESP_OK;
    }
    void NativeEngine::advanced_response(const ContactInfo &peer,const uint8_t *data,size_t len){
        if(!data||len<5||len>MAX_PACKET_PAYLOAD)return;
        const int64_t now=esp_timer_get_time();const auto tag=native_wire::get32(data);
        const bool temporary=peer.type==ADV_TYPE_NONE;
        if(temporary&&!transient_response_allowed(peer.id.pub_key,tag,now))return;
        if(!advanced_.matches(peer.id.pub_key,tag,now)||advanced_.command==52){
            if(!temporary&&unsolicited_allowed(advanced_,peer.id.pub_key,tag)&&
                !(advanced_result_.length>=6&&advanced_result_.bytes[0]==0x8c&&native_wire::get32(advanced_result_.bytes+2)==tag))data_push_.push_response(data,len);
            return;
        }
        const auto cmd=advanced_.command;
        if(!encode_advanced_peer(cmd,advanced_.session,peer.id.pub_key,data,len,advanced_result_))return;
        std::memcpy(advanced_result_peer_,peer.id.pub_key,32);
        if(cmd==26 && advanced_result_.bytes[0]==0x85 && data[4]==RESP_SERVER_LOGIN_OK && len>=13 && data[5]){
            auto *c=connection(peer.id.pub_key);if(!c)for(auto &slot:connections_)if(!slot.interval_ms){c=&slot;break;}
            if(c){cancel_queued(c->packet);std::memcpy(c->key,peer.id.pub_key,32);c->interval_ms=uint32_t(data[5])*16000;c->touch(now);}
        }
        if(cmd==26 && advanced_result_.bytes[0]==0x86){if(auto *c=connection(peer.id.pub_key))close_connection(*c);}
        touch_connection(peer.id.pub_key,now);advanced_.clear();++status_.advanced_completed;
    }
    void NativeEngine::Chat::onTraceRecv(mesh::Packet *p,uint32_t tag,uint32_t auth,uint8_t flags,const uint8_t *snrs,const uint8_t *hashes,uint8_t len){
        if(!owner_.advanced_.trace_matches(tag,auth,esp_timer_get_time()) || flags!=owner_.advanced_.trace_flags || len!=owner_.advanced_.trace_size || std::memcmp(hashes,owner_.advanced_.trace_path,len))return;
        if(encode_advanced_trace(owner_.advanced_.session,tag,auth,flags,hashes,len,snrs,p->path_len,int8_t(p->getSNR()*4),owner_.advanced_result_)){owner_.advanced_.clear();++owner_.status_.advanced_completed;}
    }
}
