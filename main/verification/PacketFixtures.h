#pragma once
#include "VerificationSuites.h"
namespace watch_verification {
    // This fixture uses the actual pinned upstream Dispatcher/Mesh/BaseChatMesh
    // and the production packet pool/cache. Its radio cannot access hardware.
    // The policy callbacks below belong ONLY to this independent test instance;
    // this is not injection into the live NativeEngine or a test of BLE delivery.
    static_assert(MAX_CONTACTS==storage_config::max_contacts);
    static_assert(MAX_GROUP_CHANNELS==storage_config::max_channels);
    class AdvertFixtureRng final : public mesh::RNG {
    public:
        explicit AdvertFixtureRng(uint8_t seed): seed_(seed) {}
        void random(uint8_t *dest,size_t n) override {
            for(size_t i=0;i<n;++i) dest[i]=uint8_t(seed_+i);
            ++seed_;
        }
    private:
        uint8_t seed_;
    };
    class AdvertFixtureMillis final : public mesh::MillisecondClock {
    public:
        unsigned long now=1000;
        unsigned long getMillis() override {return now;}
    };
    class AdvertFixtureUtc final : public mesh::RTCClock {
    public:
        uint32_t now=1000;
        uint32_t getCurrentTime() override {return now;}
        void setCurrentTime(uint32_t value) override {now=value;}
    };
    class AdvertFixtureRadio final : public mesh::Radio {
    public:
        bool inject(const mesh::Packet &packet){
            if(length_)return false;
            length_=packet.writeTo(raw_);return length_!=0;
        }
        bool pending() const {return length_!=0;}
        int recvRaw(uint8_t *dest,int size) override {
            if(size<length_){length_=0;return 0;}
            const int n=length_;std::memcpy(dest,raw_,n);length_=0;return n;
        }
        uint32_t getEstAirtimeFor(int) override {return 100;}
        float packetScore(float,int) override {return 1.f;}
        bool startSendRaw(const uint8_t *,int) override {++unexpected_tx;return false;}
        bool isSendComplete() override {return false;}
        void onSendFinished() override {}
        bool isInRecvMode() const override {return true;}
        float getLastRSSI() const override {return -90.f;}
        float getLastSNR() const override {return 5.f;}
        unsigned unexpected_tx=0;
    private:
        uint8_t raw_[MAX_TRANS_UNIT]{};
        int length_=0;
    };
    class AdvertFixtureChat final : public BaseChatMesh {
    public:
        AdvertFixtureChat(AdvertFixtureRadio &radio,AdvertFixtureMillis &ms,AdvertFixtureRng &rng,
                          AdvertFixtureUtc &utc,meshcore::engine::PacketPool &pool,SimpleMeshTables &tables,
                          meshcore::engine::AdvertCache &cache)
            :BaseChatMesh(radio,ms,rng,utc,pool,tables),radio_(radio),ms_(ms),utc_(utc),cache_(cache){}
        bool auto_add=false,overwrite=false;
        uint8_t allowed_types=0,max_hops=0;
        unsigned discoveries=0,stored=0,manual=0,full=0,replaced=0;
        uint8_t replaced_key[32]{};
        bool inject_advert(const mesh::LocalIdentity &peer,uint32_t timestamp,uint8_t type,const char *name,
                           uint8_t hops=0,bool corrupt=false,bool position=false){
            if(hops>63)return false;
            uint8_t data[MAX_ADVERT_DATA_SIZE]{};
            AdvertDataBuilder builder(type,name);
            AdvertDataBuilder located(type,name,51.25,-7.5);
            const auto length=position?located.encodeTo(data):builder.encodeTo(data);
            utc_.now=timestamp;
            auto *packet=createAdvert(peer,data,length);
            utc_.now=2000; // separate local reception clock from remote timestamp
            if(!packet)return false;
            // Construct a received wire frame. Do NOT call sendFlood/sendZeroHop:
            // these enqueue TX and mark our isolated duplicate table as seen.
            packet->header=uint8_t((PAYLOAD_TYPE_ADVERT<<PH_TYPE_SHIFT)|(hops?ROUTE_TYPE_FLOOD:ROUTE_TYPE_DIRECT));
            packet->path_len=hops;
            for(uint8_t i=0;i<hops;++i)packet->path[i]=uint8_t(0x20+i);
            if(corrupt)packet->payload[PUB_KEY_SIZE+4]^=1; // corrupt only the signature
            const bool queued=radio_.inject(*packet);
            releasePacket(packet);
            ms_.now+=100;
            if(queued)loop(); // real upstream Dispatcher parses the raw bytes
            return queued && !radio_.pending();
        }
    protected:
        mesh::DispatcherAction onRecvPacket(mesh::Packet *packet) override {
            return packet->getPayloadType()==PAYLOAD_TYPE_ADVERT?mesh::Mesh::onRecvPacket(packet):ACTION_RELEASE;
        }
        int calcRxDelay(float,uint32_t) const override {return 0;}
        bool allowPacketForward(const mesh::Packet *) override {return false;}
        bool isAutoAddEnabled() const override {return auto_add;}
        bool shouldAutoAddContactType(uint8_t type) const override {
            return type>=ADV_TYPE_CHAT && type<=ADV_TYPE_SENSOR && (auto_add || (allowed_types&(1u<<type)));
        }
        bool shouldOverwriteWhenFull() const override {return overwrite;}
        uint8_t getAutoAddMaxHops() const override {return max_hops;}
        void onContactsFull() override {++full;}
        void onContactOverwrite(const uint8_t *key) override {++replaced;std::memcpy(replaced_key,key,32);}
        void onDiscoveredContact(ContactInfo &contact,bool is_new,uint8_t len,const uint8_t *path) override {
            ++discoveries;if(is_new)++manual;else ++stored;
            if(!mesh::Packet::isValidPathLen(len)||!path)return;
            AdvertPath p{};std::memcpy(p.public_key,contact.id.pub_key,32);p.path_len=len;
            std::memcpy(p.path,path,size_t((len>>6)+1)*(len&63));
            p.received_us=int64_t(ms_.now)*1000;p.received_utc=contact.lastmod;p.advert_timestamp=contact.last_advert_timestamp;
            p.rssi_dbm=radio_.getLastRSSI();p.snr_db=radio_.getLastSNR();cache_.put(p);
        }
        ContactInfo *processAck(const uint8_t *) override {return nullptr;}
        void onContactPathUpdated(const ContactInfo &) override {}
        void onMessageRecv(const ContactInfo &,mesh::Packet *,uint32_t,const char *) override {}
        void onCommandDataRecv(const ContactInfo &,mesh::Packet *,uint32_t,const char *) override {}
        void onCLICommandRecv(const ContactInfo &,mesh::Packet *,uint32_t,const char *,char *reply) override {if(reply)*reply=0;}
        void onSignedMessageRecv(const ContactInfo &,mesh::Packet *,uint32_t,const uint8_t *,const char *) override {}
        uint32_t calcFloodTimeoutMillisFor(uint32_t) const override {return 0;}
        uint32_t calcDirectTimeoutMillisFor(uint32_t,uint8_t) const override {return 0;}
        void onSendTimeout() override {}
        void onChannelMessageRecv(const mesh::GroupChannel &,mesh::Packet *,uint32_t,const char *) override {}
        uint8_t onContactRequest(const ContactInfo &,uint32_t,const uint8_t *,uint8_t,uint8_t *) override {return 0;}
        void onContactResponse(const ContactInfo &,const uint8_t *,uint8_t) override {}
    private:
        AdvertFixtureRadio &radio_;
        AdvertFixtureMillis &ms_;
        AdvertFixtureUtc &utc_;
        meshcore::engine::AdvertCache &cache_;
    };
    struct AdvertFixture {
        AdvertFixtureRadio radio{};
        AdvertFixtureMillis ms{};
        AdvertFixtureUtc utc{};
        AdvertFixtureRng rng{0x10};
        meshcore::engine::PacketPool pool{};
        SimpleMeshTables tables{};
        meshcore::engine::AdvertCache cache{};
        AdvertFixtureChat chat{radio,ms,rng,utc,pool,tables,cache};
    };
    // Two independent upstream engines with genuine crypto. Their fake radios
    // only inject serialized packets; no production radio, Store or NVS writes.
    class MessageFixtureChat final : public BaseChatMesh {
    public:
        MessageFixtureChat(AdvertFixtureRadio &radio,AdvertFixtureMillis &ms,AdvertFixtureRng &rng,
            AdvertFixtureUtc &utc,engine::PacketPool &pool,SimpleMeshTables &tables,engine::MessageInbox &inbox,engine::MessageTracker &tracker)
            :BaseChatMesh(radio,ms,rng,utc,pool,tables),ms_(ms),pool_(pool),inbox_(inbox),tracker_(tracker){}
        uint64_t last_id=0;
        unsigned path_updates=0;
        bool advanced_mode=false;
        engine::AdvancedPending advanced_pending{};
        AdvancedFrame advanced_reply{};
        unsigned requests=0;
        const NodeSettings *telemetry_settings=nullptr;
        telemetry::Sample telemetry_sample{};
        unsigned telemetry_reads=0;
        engine::BinaryRepository *binary=nullptr;
        engine::CliRepository *cli=nullptr;
        engine::TransientPeer *transient=nullptr;
        engine::DataPushQueue *data_push=nullptr;
        engine::ScopeSelection *data_scope=nullptr;
        uint8_t default_scope[16]{};
        bool add_peer(const mesh::LocalIdentity &id){
            ContactInfo c{};std::memcpy(c.id.pub_key,id.pub_key,32);std::strcpy(c.name,"Fixture peer");
            c.type=ADV_TYPE_CHAT;c.out_path_len=0;return addContact(c);
        }
        bool queue_private(const uint8_t key[32],uint32_t ts,uint8_t attempt,const char *text,MessageSendResult &out){
            auto *c=lookupContactByPubKey(key,32);if(!c || !tracker_.can_queue(true))return false;
            const int before=pool_.getOutboundTotal();uint32_t token=0,timeout=0;
            const int rc=sendMessage(*c,ts,attempt,text,token,timeout);
            if(rc==MSG_SEND_FAILED || pool_.getOutboundTotal()!=before+1)return false;
            auto *p=pool_.getOutboundByIdx(before);if(!p)return false;
            MessageRecord r{};r.outgoing=true;r.sender_timestamp=ts;r.companion_synced=true;
            std::memcpy(r.conversation,key,32);std::strcpy(r.text,text);
            bool inserted=false;auto &record=inbox_.retain(r,inserted);
            if(!tracker_.queued(record,p,true,token,timeout,1,int64_t(ms_.now)*1000)){pool_.free(pool_.removeOutboundByIdx(before));return false;}
            out={rc==MSG_SEND_SENT_FLOOD,token,timeout,record.id};return true;
        }
    protected:
        mesh::DispatcherAction onRecvPacket(mesh::Packet *p) override {
            switch(p->getPayloadType()){
                case PAYLOAD_TYPE_TXT_MSG:case PAYLOAD_TYPE_GRP_TXT:case PAYLOAD_TYPE_PATH:case PAYLOAD_TYPE_ACK:case PAYLOAD_TYPE_MULTIPART:
                    return mesh::Mesh::onRecvPacket(p);
                case PAYLOAD_TYPE_GRP_DATA:case PAYLOAD_TYPE_RAW_CUSTOM:case PAYLOAD_TYPE_CONTROL:
                    return binary||data_push?mesh::Mesh::onRecvPacket(p):ACTION_RELEASE;
                case PAYLOAD_TYPE_REQ:case PAYLOAD_TYPE_RESPONSE:case PAYLOAD_TYPE_ANON_REQ:
                    return advanced_mode?mesh::Mesh::onRecvPacket(p):ACTION_RELEASE;
                default:return ACTION_RELEASE;
            }
        }
        int calcRxDelay(float,uint32_t) const override {return 0;}
        bool allowPacketForward(const mesh::Packet *) override {return false;}
        void onDiscoveredContact(ContactInfo &,bool,uint8_t,const uint8_t *) override {}
        void onPeerDataRecv(mesh::Packet *p,uint8_t type,int sender,const uint8_t *secret,uint8_t *data,size_t len) override {
            if(advanced_mode && (type==PAYLOAD_TYPE_REQ||type==PAYLOAD_TYPE_RESPONSE)){
                if(len>4&&len<=MAX_PACKET_PAYLOAD)BaseChatMesh::onPeerDataRecv(p,type,sender,secret,data,len);
                return;
            }
            if(type!=PAYLOAD_TYPE_TXT_MSG || len<=5 || len>MAX_PACKET_PAYLOAD)return;
            const auto type_flags=data[4]>>2;
            const size_t prefix=(type_flags==TXT_TYPE_PLAIN||(cli&&engine::cli_type(type_flags)))?5:type_flags==TXT_TYPE_SIGNED_PLAIN?9:0;
            if(!prefix || !engine::valid_message_text(data,len,prefix))return;
            uint8_t checked[MAX_PACKET_PAYLOAD+2]{};std::memcpy(checked,data,len);
            BaseChatMesh::onPeerDataRecv(p,type,sender,secret,checked,len);
            meshcore_port::crypto::wipe(checked,sizeof(checked));
        }
        ContactInfo *processAck(const uint8_t *data) override {
            uint32_t token=0;std::memcpy(&token,data,4);uint8_t key[32]{};
            return tracker_.acknowledge(token,nullptr,int64_t(ms_.now)*1000,inbox_,key)?lookupContactByPubKey(key,32):nullptr;
        }
        void onContactPathUpdated(const ContactInfo &) override {++path_updates;}
        void receive_private(const ContactInfo &c,uint32_t stamp,const char *text,const uint8_t *prefix){
            MessageRecord r{};r.kind=prefix?MessageKind::signed_direct:MessageKind::direct;
            std::memcpy(r.conversation,c.id.pub_key,32);if(prefix)std::memcpy(r.signed_sender_prefix,prefix,4);
            std::strcpy(r.text,text);r.sender_timestamp=stamp;bool inserted=false;last_id=inbox_.retain(r,inserted).id;
        }
        void onMessageRecv(const ContactInfo &c,mesh::Packet *,uint32_t stamp,const char *text) override {receive_private(c,stamp,text,nullptr);}
        void onSignedMessageRecv(const ContactInfo &c,mesh::Packet *,uint32_t stamp,const uint8_t *prefix,const char *text) override {receive_private(c,stamp,text,prefix);}
        void onCommandDataRecv(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const char *text) override {
            if(cli)engine::capture_cli(*cli,c,*p,stamp,TXT_TYPE_CLI_DATA,text,inbox_.latest_received_id(),binary?binary->sequence():0);
        }
        void onCLICommandRecv(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const char *text,char *reply) override {
            if(reply)*reply=0;
            if(cli)engine::capture_cli(*cli,c,*p,stamp,TXT_TYPE_CLI_COMMAND,text,inbox_.latest_received_id(),binary?binary->sequence():0);
        }
        uint32_t calcFloodTimeoutMillisFor(uint32_t ms) const override {return 500+16*ms;}
        uint32_t calcDirectTimeoutMillisFor(uint32_t ms,uint8_t path) const override {return 500+(6*ms+250)*((path&63)+1);}
        void onSendTimeout() override {}
        void onChannelMessageRecv(const mesh::GroupChannel &,mesh::Packet *,uint32_t stamp,const char *text) override {
            if(std::strlen(text)>message_text_max)return;
            MessageRecord r{};r.kind=MessageKind::channel;r.conversation[0]=1;r.sender_timestamp=stamp;std::strcpy(r.text,text);
            bool inserted=false;last_id=inbox_.retain(r,inserted).id;
        }
        void onGroupDataRecv(mesh::Packet *p,uint8_t type,const mesh::GroupChannel &ch,uint8_t *data,size_t len) override {
            if(type!=PAYLOAD_TYPE_GRP_DATA||engine::valid_binary_plain(data,len))BaseChatMesh::onGroupDataRecv(p,type,ch,data,len);
        }
        void onChannelDataRecv(const mesh::GroupChannel &,mesh::Packet *p,uint16_t type,const uint8_t *data,size_t len) override {
            if(!binary||len>binary_payload_max)return;
            BinaryRecord r{};r.channel[0]=1;r.type=type;r.length=uint8_t(len);r.path_len=p->isRouteFlood()?uint8_t(p->path_len):0xff;
            r.snr_q4=engine::data_signal(p->getSNR()*4);r.text_before_id=inbox_.latest_received_id();if(len)std::memcpy(r.payload,data,len);binary->retain(r);
        }
        void logRxRaw(float snr,float rssi,const uint8_t *data,int len) override {
            if(data_push&&len>0)data_push->push(0x88,snr,rssi,0xff,data,size_t(len));
        }
        void onRawDataRecv(mesh::Packet *p) override {if(data_push)data_push->push(0x84,p->getSNR(),-90.f,0xff,p->payload,p->payload_len);}
        void onControlDataRecv(mesh::Packet *p) override {if(data_push)data_push->push(0x8e,p->getSNR(),-90.f,uint8_t(p->path_len),p->payload,p->payload_len);}
        void sendFloodScoped(const mesh::GroupChannel &ch,mesh::Packet *p,uint32_t delay) override {
            if(!data_scope){BaseChatMesh::sendFloodScoped(ch,p,delay);return;}
            if(const auto *key=data_scope->effective(default_scope)){
                uint16_t codes[2]={engine::scope_transport_code(key,p->getPayloadType(),p->payload,p->payload_len),0};sendFlood(p,codes,delay,1);
            }else sendFlood(p,delay,1);
        }
        void onAnonDataRecv(mesh::Packet *,const uint8_t *secret,const mesh::Identity &sender,uint8_t *data,size_t len) override {
            if(!advanced_mode||len<5||!lookupContactByPubKey(sender.pub_key,32))return;
            uint8_t reply[13]{};size_t n=0;
            if(len>=8&&!std::memcmp(data+4,"test",4)){
                engine::advanced_put32(reply,2001);reply[4]=0;reply[5]=1;reply[6]=1;reply[7]=3;reply[12]=2;n=13;
            }else if(data[4]==7){std::memcpy(reply,data,4);reply[4]=7;reply[5]=0x42;n=6;}
            if(n){
                // Match the server's delayed-response behavior: Dispatcher::loop()
                // calls checkSend after RX. A zero-delay reply would be consumed by
                // the fake radio (startSendRaw deliberately fails) before transfer().
                constexpr uint32_t fixture_reply_delay_ms=600;
                uint8_t path[1]{};
                if(auto *packet=createDatagram(PAYLOAD_TYPE_RESPONSE,sender,secret,reply,n))
                    sendDirect(packet,path,0,fixture_reply_delay_ms);
            }
        }
        uint8_t onContactRequest(const ContactInfo &peer,uint32_t stamp,const uint8_t *data,uint8_t len,uint8_t *reply) override {
            if(telemetry_settings)return peer.type==ADV_TYPE_NONE?0:telemetry::reply(*telemetry_settings,peer.flags,stamp,data,len,reply,telemetry::max_response,
                [this](uint8_t){++telemetry_reads;return telemetry_sample;});
            if(!advanced_mode||!len)return 0;
            ++requests;engine::advanced_put32(reply,stamp);
            reply[4]=data[0];reply[5]=0x42;return 6;
        }
        void onContactResponse(const ContactInfo &c,const uint8_t *data,uint8_t len) override {
            if(!advanced_mode||len<=4)return;
            const auto tag=engine::advanced_u32(data);const auto now=int64_t(ms_.now)*1000;
            if(c.type==ADV_TYPE_NONE&&(!transient||!transient->response_allowed(advanced_pending,c.id.pub_key,tag,now)))return;
            if(advanced_pending.matches(c.id.pub_key,tag,now)){
                if(engine::encode_advanced_peer(advanced_pending.command,advanced_pending.session,c.id.pub_key,data,len,advanced_reply))advanced_pending.clear();
            }else if(c.type!=ADV_TYPE_NONE&&data_push&&engine::unsolicited_allowed(advanced_pending,c.id.pub_key,tag))data_push->push_response(data,len);
        }
        bool onContactPathRecv(ContactInfo &from,uint8_t *in_path,uint8_t in_len,uint8_t *out_path,uint8_t out_len,uint8_t extra_type,uint8_t *extra,uint8_t extra_len) override {
            if(advanced_mode&&extra_type==PAYLOAD_TYPE_RESPONSE&&extra_len>4&&advanced_pending.command==52&&advanced_pending.matches(from.id.pub_key,engine::advanced_u32(extra),int64_t(ms_.now)*1000)){
                if(engine::encode_discovered_path(advanced_pending.session,from.id.pub_key,out_len,out_path,in_len,in_path,advanced_reply))advanced_pending.clear();
                return false;
            }
            return BaseChatMesh::onContactPathRecv(from,in_path,in_len,out_path,out_len,extra_type,extra,extra_len);
        }
    private:
        AdvertFixtureMillis &ms_;
        engine::PacketPool &pool_;
        engine::MessageInbox &inbox_;
        engine::MessageTracker &tracker_;
    };
    struct MessageFixture {
        AdvertFixtureRadio radio{};
        AdvertFixtureMillis ms{};
        AdvertFixtureUtc utc{};
        AdvertFixtureRng rng{0x42};
        engine::PacketPool pool{};
        SimpleMeshTables tables{};
        engine::MessageInbox inbox{};
        engine::MessageTracker tracker{};
        MessageFixtureChat chat{radio,ms,rng,utc,pool,tables,inbox,tracker};
        bool transfer(MessageFixture &receiver,bool corrupt=false){
            auto *p=pool.removeOutboundByIdx(0);if(!p)return false;
            ms.now+=100;tracker.terminal(p,true,int64_t(ms.now)*1000,inbox);
            if(corrupt && p->payload_len>2)p->payload[2]^=1;
            const bool ok=receiver.radio.inject(*p);pool.free(p);
            receiver.ms.now=ms.now;if(ok)receiver.chat.loop();
            return ok && !receiver.radio.pending();
        }
    };
}
