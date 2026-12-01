// Optional alternative Main entry point. Excluded from the ordinary build.
// This file is retained; live-sync injection hooks compile only in opt-in verification builds.
#include "core.h"
#include "hardware.h"
#include "MeshCoreApp.h"
#include "LiveSyncVerification.h"
#include "PacketPool.h"
#include "AdvertCache.h"
#include "MessageDelivery.h"
#include "MessageValidation.h"
#include "MessageSyncIndex.h"
#include "MessageSyncFrame.h"
#include "MessageSyncSession.h"
#include <helpers/BaseChatMesh.h>
#include <helpers/SimpleMeshTables.h>
#include "services.h"
#include "watch_ui.h"
#include "MeshIdentityStore.h"
#include "CryptoSupport.h"
#include "Scheduler.h"
#include "Bluetooth.h"
#include "AXP2101.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <cstring>
#include <cstdio>
#include <new>

namespace {
    using namespace meshcore;
    constexpr char tag[]="STORAGE_TEST", marker[]="MC44-Verification", channel_name[]="MC44-Test";
#ifdef MESHCORE_VERIFY_STORAGE_WRITES
    constexpr bool exercise_writes=true;
#else
    constexpr bool exercise_writes=false;
#endif
    // Fixed seed ONLY for a test peer, never used to generate the device identity.
    class FixtureRng final : public mesh::RNG {
        void random(uint8_t *dest,size_t n) override { for(size_t i=0;i<n;++i) dest[i]=uint8_t(i+1); }
    };
    enum class Phase : uint8_t { startup, identity_pending, issue, wait_command, wait_batch, finished };
    Phase phase=Phase::startup;
    unsigned passed=0, failed=0, step=0;
    int64_t limit=0, first_deadline=-1;
    uint32_t previous_revision=0, batches_before=0, rx_before=0;
    ContactRecord contact{};
    NodeSettings updated{};
    ChannelConfig channel{};
    // Crypto routines have substantial stack requirements. Keep this one-shot
    // verification worker out of production Main and the live MeshCore owner.
    constexpr uint32_t identity_stack_bytes=24*1024;
    struct IdentityResult {
        bool matches=false, signature=false, shared_secret=false;
        uint8_t peer_public_key[32]{};
    };
    IdentityInfo identity_request{};
    IdentityResult identity_result{};
    StaticSemaphore_t identity_done_storage{};
    SemaphoreHandle_t identity_done=nullptr;
    void check(bool result,const char *label){
        if(result){ ++passed; ESP_LOGI(tag,"PASS: %s",label); }
        else{ ++failed; ESP_LOGE(tag,"FAIL: %s",label); }
    }
    void finish(){
        phase=Phase::finished;
        ESP_LOGI(tag,"FINISHED passed=%u failed=%u; worker stack free=%lu bytes; main stack free=%lu bytes",passed,failed,
            static_cast<unsigned long>(get_status().stack_high_watermark_bytes),
            static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));
    }
    // This fixture uses the actual pinned upstream Dispatcher/Mesh/BaseChatMesh
    // and the production packet pool/cache. Its radio cannot access hardware.
    // The policy callbacks below belong ONLY to this independent test instance;
    // this is not injection into the live NativeEngine or a test of BLE delivery.
    static_assert(MAX_CONTACTS==storage_config::max_contacts);
    static_assert(MAX_GROUP_CHANNELS==storage_config::max_channels);
    constexpr unsigned advert_check_count=16;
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
    struct AdvertResult {unsigned passed=0,failed=0;};
    AdvertResult verify_signed_adverts(){
        constexpr char advert_tag[]="ADVERT_TEST";
        AdvertResult result{};
        auto expect=[&](bool ok,const char *label){
            if(ok){++result.passed;ESP_LOGI(advert_tag,"PASS: %s",label);}
            else{++result.failed;ESP_LOGE(advert_tag,"FAIL: %s",label);}
        };
        void *memory=heap_caps_malloc(sizeof(AdvertFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(memory!=nullptr,"isolated upstream engine, packet pool and path cache allocated in PSRAM");
        if(!memory)return result;
        auto *f=new(memory) AdvertFixture{};
        auto &chat=f->chat;
        // Deterministic test identities; never use the live device key or send RF.
        AdvertFixtureRng a_rng(0x30),b_rng(0x60),c_rng(0x90),local_rng(0xc0);
        mesh::LocalIdentity a(&a_rng),b(&b_rng),c(&c_rng),local(&local_rng);
        chat.self_id=local;chat.begin();
        auto inject=[&](const mesh::LocalIdentity &peer,uint32_t ts,uint8_t type,const char *name,uint8_t hops=0,bool corrupt=false,bool position=false){
            return chat.inject_advert(peer,ts,type,name,hops,corrupt,position);
        };
        auto lookup=[&](const mesh::LocalIdentity &peer){return chat.lookupContactByPubKey(peer.pub_key,32);};
        auto unchanged=[&](unsigned before){return chat.discoveries==before;};
        expect(inject(a,101,ADV_TYPE_CHAT,"Fixture A") && chat.manual==1 && chat.getNumContacts()==0,
            "valid signed zero-hop advert discovered in manual mode without saving");
        unsigned before=chat.discoveries;
        expect(inject(a,101,ADV_TYPE_CHAT,"Fixture A") && unchanged(before) && f->tables.getNumDirectDups()>0,
            "identical packet rejected by upstream duplicate table");
        expect(inject(a,102,ADV_TYPE_CHAT,"Forged",0,true) && unchanged(before) && chat.getNumContacts()==0,
            "corrupted signature rejected without contact or discovery mutation");
        expect(inject(local,103,ADV_TYPE_CHAT,"Fixture Self") && unchanged(before),"own signed advertisement ignored");
        chat.auto_add=true;
        expect(inject(a,104,ADV_TYPE_CHAT,"Fixture A") && chat.stored==1 && chat.getNumContacts()==1 && lookup(a),
            "auto-add saves authenticated peer in upstream database");
        before=chat.discoveries;
        expect(inject(a,103,ADV_TYPE_CHAT,"Replay with different payload") && unchanged(before) && lookup(a) && lookup(a)->last_advert_timestamp==104,
            "older signed advert with different payload rejected as known-contact replay");
        if(auto *contact=lookup(a)){contact->flags=1;contact->out_path_len=1;contact->out_path[0]=0x55;}
        expect(inject(a,105,ADV_TYPE_CHAT,"Updated A",1,false,true) && chat.getNumContacts()==1 && lookup(a) &&
            std::strcmp(lookup(a)->name,"Updated A")==0 && lookup(a)->last_advert_timestamp==105 &&
            lookup(a)->gps_lat==51250000 && lookup(a)->gps_lon==-7500000 && lookup(a)->flags==1 &&
            lookup(a)->out_path_len==1 && lookup(a)->out_path[0]==0x55,"newer signed advert updates contact and preserves favourite/outgoing path");
        AdvertPath path{};
        expect(f->cache.get(a.pub_key,path) && path.advert_timestamp==105 && path.received_utc==2000 && path.path_len==1 && path.path[0]==0x20 &&
            path.rssi_dbm==-90.f && path.snr_db==5.f,"incoming flood path and local reception metadata cached separately");
        chat.auto_add=false;chat.allowed_types=1u<<ADV_TYPE_CHAT;
        before=chat.manual;
        expect(inject(b,201,ADV_TYPE_REPEATER,"Fixture B") && chat.manual==before+1 && chat.getNumContacts()==1 && !lookup(b),
            "type filter reports repeater without automatic addition");
        chat.allowed_types|=1u<<ADV_TYPE_REPEATER;chat.max_hops=2;
        before=chat.manual;
        expect(inject(b,202,ADV_TYPE_REPEATER,"Fixture B",2) && chat.manual==before+1 && chat.getNumContacts()==1 && !lookup(b),
            "hop limit prevents saving two-hop advert (max_hops=2)");
        expect(inject(b,203,ADV_TYPE_REPEATER,"Fixture B",1) && chat.getNumContacts()==2 && lookup(b),
            "one-hop repeater admitted when type and hop policy permit");
        // Fill remaining slots using synthetic public-key records, NOT hundreds
        // of expensive signatures. Actual incoming full-table checks are signed.
        bool filled=true;uint8_t favourite[32]{},oldest[32]{};
        for(size_t i=0;i<storage_config::max_contacts-2;++i){
            ContactInfo entry{};entry.id.pub_key[0]=0xfa;entry.id.pub_key[1]=uint8_t(i);entry.id.pub_key[2]=uint8_t(i>>8);
            entry.id.pub_key[31]=0xa5;entry.type=ADV_TYPE_CHAT;entry.out_path_len=0xff;std::strcpy(entry.name,"Fixture filler");
            entry.lastmod=uint32_t(i+1);entry.flags=i==0?1:0;entry.shared_secret_valid=false;
            if(i==0)std::memcpy(favourite,entry.id.pub_key,32);
            if(i==1)std::memcpy(oldest,entry.id.pub_key,32);
            if(chat.lookupContactByPubKey(entry.id.pub_key,32)||!chat.addContact(entry)){filled=false;break;}
        }
        expect(filled && chat.getNumContacts()==static_cast<int>(storage_config::max_contacts),"upstream database fills all 400 persistent contact slots");
        chat.auto_add=true;chat.max_hops=0;
        before=chat.full;
        expect(inject(c,301,ADV_TYPE_CHAT,"Fixture C") && chat.full==before+1 && !lookup(c) &&
            chat.getNumContacts()==static_cast<int>(storage_config::max_contacts),"full table reports discovery/full without overwriting");
        chat.overwrite=true;
        expect(inject(c,302,ADV_TYPE_CHAT,"Fixture C") && chat.replaced==1 && !std::memcmp(chat.replaced_key,oldest,32) &&
            !chat.lookupContactByPubKey(oldest,32) && chat.lookupContactByPubKey(favourite,32) && lookup(c) &&
            chat.getNumContacts()==static_cast<int>(storage_config::max_contacts),"overwrite replaces oldest non-favourite and preserves favourite");
        expect(f->radio.unexpected_tx==0 && f->pool.getFreeCount()==static_cast<int>(meshcore::engine::PacketPool::capacity) &&
            f->pool.invalid_operations()==0 && f->pool.getOutboundTotal()==0,"all packets released; no forwarding or transmission attempted");
        // Wipe only fixture identities and temporary test memory, never live state.
        meshcore_port::crypto::wipe(&a,sizeof(a));meshcore_port::crypto::wipe(&b,sizeof(b));
        meshcore_port::crypto::wipe(&c,sizeof(c));meshcore_port::crypto::wipe(&local,sizeof(local));
        f->~AdvertFixture();meshcore_port::crypto::wipe(memory,sizeof(AdvertFixture));heap_caps_free(memory);
        return result;
    }
    AdvertResult advert_result{};
    // Two independent upstream engines with genuine crypto. Their fake radios
    // only inject serialized packets; no production radio, Store or NVS writes.
    constexpr unsigned message_check_count=15;
    class MessageFixtureChat final : public BaseChatMesh {
    public:
        MessageFixtureChat(AdvertFixtureRadio &radio,AdvertFixtureMillis &ms,AdvertFixtureRng &rng,
            AdvertFixtureUtc &utc,engine::PacketPool &pool,SimpleMeshTables &tables,engine::MessageInbox &inbox,engine::MessageTracker &tracker)
            :BaseChatMesh(radio,ms,rng,utc,pool,tables),ms_(ms),pool_(pool),inbox_(inbox),tracker_(tracker){}
        uint64_t last_id=0;
        unsigned path_updates=0;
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
                default:return ACTION_RELEASE;
            }
        }
        int calcRxDelay(float,uint32_t) const override {return 0;}
        bool allowPacketForward(const mesh::Packet *) override {return false;}
        void onDiscoveredContact(ContactInfo &,bool,uint8_t,const uint8_t *) override {}
        void onPeerDataRecv(mesh::Packet *p,uint8_t type,int sender,const uint8_t *secret,uint8_t *data,size_t len) override {
            if(type!=PAYLOAD_TYPE_TXT_MSG || len<=5 || len>MAX_PACKET_PAYLOAD)return;
            const size_t prefix=(data[4]>>2)==TXT_TYPE_PLAIN?5:(data[4]>>2)==TXT_TYPE_SIGNED_PLAIN?9:0;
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
        void onCommandDataRecv(const ContactInfo &,mesh::Packet *,uint32_t,const char *) override {}
        void onCLICommandRecv(const ContactInfo &,mesh::Packet *,uint32_t,const char *,char *reply) override {if(reply)*reply=0;}
        uint32_t calcFloodTimeoutMillisFor(uint32_t ms) const override {return 500+16*ms;}
        uint32_t calcDirectTimeoutMillisFor(uint32_t ms,uint8_t path) const override {return 500+(6*ms+250)*((path&63)+1);}
        void onSendTimeout() override {}
        void onChannelMessageRecv(const mesh::GroupChannel &,mesh::Packet *,uint32_t stamp,const char *text) override {
            if(std::strlen(text)>message_text_max)return;
            MessageRecord r{};r.kind=MessageKind::channel;r.conversation[0]=1;r.sender_timestamp=stamp;std::strcpy(r.text,text);
            bool inserted=false;last_id=inbox_.retain(r,inserted).id;
        }
        uint8_t onContactRequest(const ContactInfo &,uint32_t,const uint8_t *,uint8_t,uint8_t *) override {return 0;}
        void onContactResponse(const ContactInfo &,const uint8_t *,uint8_t) override {}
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
    AdvertResult verify_messages(){
        AdvertResult result{};constexpr char message_tag[]="MESSAGE_TEST";
        auto expect=[&](bool ok,const char *label){
            if(ok){++result.passed;ESP_LOGI(message_tag,"PASS: %s",label);}
            else{++result.failed;ESP_LOGE(message_tag,"FAIL: %s",label);}
        };
        void *am=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        void *bm=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(am && bm,"two isolated native protocol engines, inboxes and trackers in PSRAM");
        if(!am || !bm){if(am)heap_caps_free(am);if(bm)heap_caps_free(bm);return result;}
        auto *a=new(am) MessageFixture{};auto *b=new(bm) MessageFixture{};
        AdvertFixtureRng ar(0x35),br(0x95);mesh::LocalIdentity ai(&ar),bi(&br);
        a->chat.self_id=ai;b->chat.self_id=bi;a->chat.begin();b->chat.begin();
        expect(a->chat.add_peer(bi) && b->chat.add_peer(ai),"mutual isolated contacts with real upstream identities");
        MessageSendResult first{},retry{},bad{},flood{};MessageConfirmation confirmation{};
        const bool direct=a->chat.queue_private(bi.pub_key,1001,0,"Direct test",first) && !first.flood && a->transfer(*b);
        const auto *received=b->inbox.find(b->chat.last_id);
        expect(direct && received && !std::strcmp(received->text,"Direct test") && b->inbox.size()==1 && b->pool.getOutboundTotal()==1,
            "encrypted zero-hop private text retained before upstream ACK");
        expect(b->transfer(*a) && a->inbox.find(first.message_id) && a->inbox.find(first.message_id)->delivery==MessageDelivery::acknowledged &&
            a->tracker.pop_confirmation(confirmation) && confirmation.ack==first.expected_ack,"matching ACK confirms the stable outgoing record");
        const auto received_id=b->chat.last_id;
        expect(a->chat.queue_private(bi.pub_key,1001,1,"Direct test",retry) && retry.message_id==first.message_id && a->transfer(*b) &&
            b->chat.last_id==received_id && b->inbox.size()==1 && b->pool.getOutboundTotal()==1,"retry deduplicated but new upstream ACK generated");
        expect(b->transfer(*a) && a->tracker.pop_confirmation(confirmation) && confirmation.ack==retry.expected_ack,"retry ACK token remains independently matchable");
        expect(a->chat.queue_private(bi.pub_key,1002,0,"Damaged MAC",bad) && a->transfer(*b,true) && b->inbox.size()==1 && b->pool.getOutboundTotal()==0,
            "corrupted encrypted packet cannot create message or ACK");
        auto *ap=a->chat.lookupContactByPubKey(bi.pub_key,32);auto *bp=b->chat.lookupContactByPubKey(ai.pub_key,32);
        if(ap)ap->out_path_len=0xff;
        if(bp)bp->out_path_len=0xff;
        expect(ap && bp && a->chat.queue_private(bi.pub_key,1003,0,"Flood test",flood) && flood.flood && a->transfer(*b) && b->pool.getOutboundTotal()==1 &&
            b->pool.getOutboundByIdx(0)->getPayloadType()==PAYLOAD_TYPE_PATH,"flood message produces upstream encrypted path return with ACK");
        expect(b->transfer(*a) && ap && ap->out_path_len==0 && a->chat.path_updates>0 && a->inbox.find(flood.message_id) &&
            a->inbox.find(flood.message_id)->delivery==MessageDelivery::acknowledged && a->tracker.pop_confirmation(confirmation) && confirmation.ack==flood.expected_ack,
            "authenticated returned path learned and embedded ACK matched");
        expect(a->pool.getOutboundTotal()==1 && a->transfer(*b) && bp && bp->out_path_len==0 && b->chat.path_updates>0,"reciprocal direct path learned");
        ChannelDetails channel{};std::strcpy(channel.name,"Fixture group");for(size_t i=0;i<16;++i)channel.channel.secret[i]=uint8_t(i+1);
        const bool channels=a->chat.setChannel(0,channel) && b->chat.setChannel(0,channel) && a->chat.getChannel(0,channel);
        expect(channels && a->chat.sendGroupMessage(1004,channel.channel,"Fixture A","Group text",10) && a->transfer(*b) &&
            b->inbox.find(b->chat.last_id) && !std::strcmp(b->inbox.find(b->chat.last_id)->text,"Fixture A: Group text") && b->pool.getOutboundTotal()==0,
            "genuine encrypted channel text retained without ACK");
        const auto inbox_before=b->inbox.size();ChannelDetails other=channel;other.channel.secret[0]^=1;
        expect(b->chat.setChannel(0,other) && a->chat.sendGroupMessage(1005,channel.channel,"Fixture A","Wrong key",9) && a->transfer(*b) &&
            b->inbox.size()==inbox_before,"unconfigured channel key cannot deliver group text");
        const uint8_t malformed[]={0x82,0,0};const uint8_t valid[]={0,0};
        expect(!engine::valid_encrypted_path_data(malformed,sizeof(malformed),PAYLOAD_TYPE_ACK) && engine::valid_encrypted_path_data(valid,sizeof(valid),PAYLOAD_TYPE_ACK),
            "malformed decrypted path length rejected before upstream parser");
        MessageRecord filler{};filler.conversation[0]=0xfa;std::strcpy(filler.text,"Capacity fixture");bool inserted=false;
        // Yield CPU time to the idle task during the synthetic burst. These are
        // isolated objects: no live engine lock or hardware session is held.
        for(size_t i=0;i<engine::MessageInbox::capacity;++i){
            filler.sender_timestamp=uint32_t(i+4000);b->inbox.retain(filler,inserted);
            if((i+1)%16==0)vTaskDelay(2);
        }
        expect(b->inbox.size()==engine::MessageInbox::capacity && b->inbox.find(received_id)==nullptr && b->inbox.unsynced_evictions()>0,
            "full 1000-message inbox evicts oldest even if unsynchronized");
        a->tracker.expire(int64_t(a->ms.now+1000000)*1000,a->inbox);
        expect(a->inbox.find(bad.message_id) && a->inbox.find(bad.message_id)->delivery==MessageDelivery::timed_out &&
            a->pool.getFreeCount()==32 && b->pool.getFreeCount()==32 && a->pool.invalid_operations()==0 && b->pool.invalid_operations()==0 &&
            a->radio.unexpected_tx==0 && b->radio.unexpected_tx==0,"timeout recorded; every packet released without real RF transmission");
        meshcore_port::crypto::wipe(&channel,sizeof(channel));meshcore_port::crypto::wipe(&other,sizeof(other));
        meshcore_port::crypto::wipe(&ai,sizeof(ai));meshcore_port::crypto::wipe(&bi,sizeof(bi));
        a->~MessageFixture();b->~MessageFixture();meshcore_port::crypto::wipe(am,sizeof(MessageFixture));meshcore_port::crypto::wipe(bm,sizeof(MessageFixture));
        heap_caps_free(am);heap_caps_free(bm);return result;
    }
    AdvertResult message_result{};

    constexpr unsigned inbox_check_count=15;
    AdvertResult inbox_result{};
    AdvertResult verify_inbox(){
        AdvertResult result{};constexpr char inbox_tag[]="INBOX_TEST";
        auto expect=[&](bool ok,const char *label){
            if(ok){++result.passed;ESP_LOGI(inbox_tag,"PASS: %s",label);}
            else{++result.failed;ESP_LOGE(inbox_tag,"FAIL: %s",label);}
        };
        using Inbox=engine::MessageInbox;
        void *memory=heap_caps_malloc(sizeof(Inbox),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(memory!=nullptr,"isolated repository allocated in PSRAM");
        if(!memory)return result;
        auto *in=new(memory) Inbox{};
        expect(in->status().retention_seconds==86400 && in->deadline()<0 && in->size()==0,"default retention and no empty-inbox deadline");
        MessageRecord r{};r.conversation[0]=1;r.sender_timestamp=1;r.local_us=1000000;std::strcpy(r.text,"private");
        bool inserted=false;const auto first=in->retain(r,inserted).id;const auto dm=Inbox::conversation_id(r);
        uint64_t notice=0;expect(inserted && in->status().new_messages==1 && in->status().unread_count==1 && in->pop_received_notice(notice) && notice==first && in->deadline()<0,"new incoming ID, unread and notification; unsynced has no deadline");
        const auto initial_revision=in->revision();r.local_us+=1000;
        expect(in->retain(r,inserted).id==first && !inserted && in->revision()==initial_revision && !in->pop_received_notice(notice),"logical retry does not change inbox or notification");
        r.kind=MessageKind::signed_direct;r.sender_timestamp=2;const auto second=in->retain(r,inserted).id;
        r.kind=MessageKind::channel;r.sender_timestamp=3;r.local_us=3000000;r.companion_synced=true;r.outgoing=true;r.watch_read=true;
        const auto third=in->retain(r,inserted).id;const auto group=Inbox::conversation_id(r);ConversationInfo c{};
        expect(in->status().conversation_count==2 && in->conversation_at(0,in->revision(),c) && c.id.channel && c.latest_message_id==third && c.message_count==1,"private and channel identity separate; latest activity first");
        expect(in->conversation_at(1,in->revision(),c) && !c.id.channel && c.message_count==2 && c.unread_count==2 && c.latest_message_id==second,"plain and signed private messages share conversation");
        MessageInfo page[2]{};size_t written=0;const auto rev=in->revision();
        expect(in->page(dm,0,page,1,rev,written) && written==1 && page[0].id==second && in->page(dm,second,page,1,rev,written) && written==1 && page[0].id==first,"bounded newest-first cursor pages");
        in->reset_new_counter();expect(in->status().new_messages==0 && in->status().unread_count==2 && !in->page(dm,0,page,1,rev,written),"reset counter independent of read state; stale revision rejected");
        expect(in->mark_read(first) && in->status().unread_count==1 && in->status().unsynced_count==2 && in->mark_conversation_read(dm) && in->status().unread_count==0 && in->status().unsynced_count==2,"read individual/conversation does not synchronize");
        expect(!in->set_retention(0) && !in->set_retention(max_message_retention_seconds+1) && in->set_retention(2) && in->deadline()==5000000 && in->expire(4999999)==0,"validated retention and exact monotonic deadline");
        expect(in->expire(5000000)==1 && !in->find(third) && in->find(first) && in->find(second) && in->status().conversation_count==1 && in->deadline()<0,"synchronized expiry removes empty conversation and preserves old unsynced messages");
        expect(in->mark_synced(second) && in->deadline()==3001000 && in->expire(5000000)==1 && !in->find(second) && in->find(first),"late synchronization of already old message becomes immediately eligible");
        expect(in->conversation_at(0,in->revision(),c) && c.latest_message_id==first && c.message_count==1 && in->page(group,0,page,1,in->revision(),written) && written==0,"latest-summary fallback and empty page after expiry");
        // Simulate a driver-owned response referencing the first message.
        companion::SyncTransfer in_flight;in_flight.prepare(first,7);in_flight.queued(10,0);
        r={};r.outgoing=true;r.watch_read=true;r.companion_synced=true;r.local_us=6000000;r.kind=MessageKind::channel;
        // The target watchdog observed idle starvation in this tight PSRAM
        // stress loop. Block periodically, rather than disable the watchdog or
        // change production insertion behavior. Two ticks allow idle to run
        // even when a delay begins immediately before a tick boundary.
        for(unsigned n=0;n<1000;++n){
            r.sender_timestamp=100+n;r.conversation[0]=uint8_t(n);r.conversation[1]=uint8_t(n>>8);in->retain(r,inserted);
            if((n+1)%16==0)vTaskDelay(2);
        }
        const auto completed=in_flight.finish(7,11,0);
        expect(in->size()==1000 && in->status().conversation_count==1000 && !in->find(first) && in->evictions()==1 && in->unsynced_evictions()==1 &&
            completed==first && !in->mark_synced(completed),"1000 distinct conversations; oldest eviction, slot reuse and stale sync completion");
        expect(in->expire(8000000)==1000 && in->size()==0 && in->status().conversation_count==0 && in->deadline()<0 && in->status().expired==1002 && in->status().unsynced_count==0,"bulk expiry and index/deadline recovery");
        in->~Inbox();meshcore_port::crypto::wipe(memory,sizeof(Inbox));heap_caps_free(memory);return result;
    }

    constexpr unsigned sync_check_count=20;
    AdvertResult sync_result{};
    AdvertResult verify_sync(){
        AdvertResult result{};constexpr char sync_tag[]="SYNC_TEST";
        auto expect=[&](bool ok,const char *label){
            if(ok){++result.passed;ESP_LOGI(sync_tag,"PASS: %s",label);}
            else{++result.failed;ESP_LOGE(sync_tag,"FAIL: %s",label);}
        };
        struct Fixture {engine::MessageInbox inbox;engine::MessageSyncIndex index;};
        void *memory=heap_caps_malloc(sizeof(Fixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(memory!=nullptr,"isolated inbox and routing metadata in PSRAM");
        if(!memory)return result;
        auto *f=new(memory) Fixture{};auto &in=f->inbox;auto &index=f->index;
        auto next=[&](MessageSyncCandidate &out){return in.next_unsynced([&](const MessageInfo &r,uint8_t &slot){return index.resolve(r,slot);},out);};
        MessageSyncCandidate c{};bool inserted=false;
        expect(!next(c),"empty inbox has no eligible response");
        MessageRecord r{};r.conversation[0]=1;r.conversation[31]=11;r.sender_timestamp=1;r.local_us=1000000;std::strcpy(r.text,"missing");
        const auto missing=in.retain(r,inserted).id;uint8_t missing_key[32];std::memcpy(missing_key,r.conversation,32);
        r={};for(unsigned b=0;b<6;++b)r.conversation[b]=uint8_t(0x20+b);r.conversation[31]=12;
        uint8_t peer[32];std::memcpy(peer,r.conversation,32);index.add_contact(peer);index.sort_contacts();
        r.sender_timestamp=0x44332211;r.local_us=2000000;r.snr_db=-3.25f;r.path_len=0xff;std::strcpy(r.text,"hi");
        const auto dm=in.retain(r,inserted).id;
        r.kind=MessageKind::signed_direct;r.sender_timestamp=0x88776655;r.path_len=0x41;r.signed_sender_prefix[0]=9;r.signed_sender_prefix[3]=6;
        const auto signed_dm=in.retain(r,inserted).id;
        r={};r.kind=MessageKind::channel;r.conversation[0]=3;r.conversation[31]=13;r.sender_timestamp=5;r.local_us=3000000;r.path_len=2;r.snr_db=2.5f;
        std::strcpy(r.text,"Peer: hi");uint8_t channel_key[32];std::memcpy(channel_key,r.conversation,32);index.set_channel(4,channel_key);
        const auto channel=in.retain(r,inserted).id;
        r.outgoing=true;r.watch_read=true;r.companion_synced=true;r.sender_timestamp=6;
        const auto outgoing=in.retain(r,inserted).id;
        expect(next(c) && c.message.id==dm && c.latest_received_id==channel && in.find(missing) && !in.find(missing)->companion_synced,
            "oldest eligible incoming selected; missing peer retained; outgoing excluded");
        uint8_t bytes[258]{};
        const uint8_t modern[]={16,243,0,0,0x20,0x21,0x22,0x23,0x24,0x25,0xff,0,0x11,0x22,0x33,0x44,'h','i'};
        const uint8_t legacy[]={7,0x20,0x21,0x22,0x23,0x24,0x25,0xff,0,0x11,0x22,0x33,0x44,'h','i'};
        expect(companion::encode_message(c,3,bytes,sizeof(bytes))==sizeof(modern) && !std::memcmp(bytes,modern,sizeof(modern)),"modern private frame matches exact upstream bytes");
        expect(companion::encode_message(c,2,bytes,sizeof(bytes))==sizeof(legacy) && !std::memcmp(bytes,legacy,sizeof(legacy)),"legacy private frame matches exact upstream bytes");
        expect(companion::encode_message(c,3,bytes,sizeof(modern)-1)==0 && !in.find(dm)->companion_synced,"too-small frame buffer fails without truncation or mutation");
        companion::SyncTransfer transfer;transfer.prepare(dm,7);
        expect(!transfer.finish(7,11,0) && !in.find(dm)->companion_synced,"preparing response cannot commit synchronization");
        transfer.queued(10,0);
        expect(!transfer.finish(7,10,0) && !in.find(dm)->companion_synced,"queue acceptance alone cannot commit");
        expect(!transfer.finish(7,11,1) && transfer.cancel() && !in.find(dm)->companion_synced,"failed submission leaves record pending");
        transfer.prepare(dm,7);transfer.queued(11,1);
        expect(!transfer.finish(8,12,1) && transfer.cancel() && !in.find(dm)->companion_synced,"session change cannot commit old response");
        transfer.prepare(dm,8);transfer.queued(12,1);const auto revision=in.revision();const auto old=in.status();
        const auto delivered=transfer.finish(8,13,1);
        expect(delivered==dm && in.mark_synced(delivered) && in.revision()!=revision && in.size()==old.count && in.status().unread_count==old.unread_count &&
            in.status().new_messages==old.new_messages && in.status().unsynced_count+1==old.unsynced_count && !transfer.finish(8,13,1),"successful submission commits exactly one retained record, read/new unchanged");
        const uint8_t signed_expected[]={16,243,0,0,0x20,0x21,0x22,0x23,0x24,0x25,0x41,2,0x55,0x66,0x77,0x88,9,0,0,6,'h','i'};
        expect(next(c) && c.message.id==signed_dm && companion::encode_message(c,3,bytes,sizeof(bytes))==sizeof(signed_expected) && !std::memcmp(bytes,signed_expected,sizeof(signed_expected)),"signed private frame preserves room sender prefix and encoded path");
        expect(companion::encode_message(c,0,bytes,sizeof(bytes))==19 && bytes[0]==7 && bytes[8]==2 && bytes[13]==9 && bytes[16]==6,"legacy signed private frame");
        in.mark_synced(signed_dm);
        const uint8_t group_modern[]={17,10,0,0,4,2,0,5,0,0,0,'P','e','e','r',':',' ','h','i'};
        const uint8_t group_legacy[]={8,4,2,0,5,0,0,0,'P','e','e','r',':',' ','h','i'};
        expect(next(c) && c.message.id==channel && companion::encode_message(c,7,bytes,sizeof(bytes))==sizeof(group_modern) && !std::memcmp(bytes,group_modern,sizeof(group_modern)),"modern channel frame exact bytes");
        expect(companion::encode_message(c,1,bytes,sizeof(bytes))==sizeof(group_legacy) && !std::memcmp(bytes,group_legacy,sizeof(group_legacy)),"legacy channel frame exact bytes");
        index.clear_channels();uint8_t replacement[32]{};replacement[0]=9;index.set_channel(4,replacement);
        expect(!next(c) && !in.find(channel)->companion_synced && !in.find(missing)->companion_synced && in.find(outgoing)->companion_synced,"replaced or deleted channel skipped, not marked; no more eligible");
        index.set_channel(19,channel_key);
        expect(next(c) && c.message.id==channel && c.channel_slot==19 && companion::encode_message(c,3,bytes,sizeof(bytes))==sizeof(group_modern) && bytes[4]==19,"channel resolves current slot from opaque identity");
        index.add_contact(missing_key);uint8_t collision[32];std::memcpy(collision,missing_key,32);collision[31]^=1;index.add_contact(collision);index.sort_contacts();
        expect(next(c) && c.message.id==channel && in.find(missing) && !in.find(missing)->companion_synced,"ambiguous private prefix skipped without misattribution");
        index.clear_contacts();index.add_contact(missing_key);index.sort_contacts();
        expect(next(c) && c.message.id==missing && c.channel_slot==0xff,"restored unique peer becomes eligible in original order");
        companion::WaitingLatch latch;
        expect(latch.should_notify(missing,channel) && !latch.should_notify(missing,channel) && latch.should_notify(missing,channel+1) &&
            (latch.reset(),latch.should_notify(missing,channel+1)) && !latch.should_notify(0,channel+1),"waiting notification is edge-triggered and resets on reconnect");
        f->~Fixture();meshcore_port::crypto::wipe(memory,sizeof(Fixture));heap_caps_free(memory);return result;
    }

    void verify_engine_pool(){
        // Independent, verification-only pool; never touch the live owner's pool.
        using Pool = meshcore::engine::PacketPool;
        void *memory=heap_caps_malloc(sizeof(Pool),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        check(memory!=nullptr,"verification pool allocated in PSRAM");
        if(!memory) return;
        auto *pool=new(memory) Pool{};
        mesh::Packet *packets[Pool::capacity]{};
        bool all=true;
        for(auto &packet:packets){ packet=pool->allocNew(); all=all && packet!=nullptr; }
        check(all && pool->getFreeCount()==0 && pool->allocNew()==nullptr && pool->exhaustions()==1,"packet pool exhaustion is bounded");
        if(all){
            pool->queueOutbound(packets[0],3,100);
            pool->queueOutbound(packets[1],1,100);
            pool->queueOutbound(packets[2],1,100);
            pool->queueInbound(packets[3],2);
            const bool early=pool->getNextOutbound(99)==nullptr && pool->getNextInbound(UINT32_MAX)==nullptr;
            check(early,"packet queue deadlines including wraparound");
            auto *first=pool->getNextOutbound(100);
            auto *second=pool->getNextOutbound(100);
            auto *third=pool->getNextOutbound(100);
            auto *inbound=pool->getNextInbound(2);
            check(first==packets[1] && second==packets[2] && third==packets[0] && inbound==packets[3],"packet priority and FIFO order");
        }
        for(auto *packet:packets) pool->free(packet);
        check(pool->getFreeCount()==static_cast<int>(Pool::capacity) && pool->invalid_operations()==0,"all packet slots returned without ownership errors");
        pool->~Pool();heap_caps_free(memory);
    }
    void verify_advert_cache(){
        using Cache=meshcore::engine::AdvertCache;
        void *memory=heap_caps_malloc(sizeof(Cache),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        check(memory!=nullptr,"verification advert path cache allocated in PSRAM");
        if(!memory)return;
        auto *cache=new(memory) Cache{};
        AdvertPath path{},out{};
        for(size_t i=0;i<Cache::capacity;++i){
            path.public_key[0]=1;path.public_key[1]=uint8_t(i);path.received_us=int64_t(i);cache->put(path);
        }
        check(cache->size()==128,"advert path cache capacity");
        path.public_key[1]=0;path.received_us=500;cache->put(path);
        path.public_key[0]=2;path.received_us=501;cache->put(path);
        uint8_t key[32]{1,1};
        check(!cache->get(key,out) && cache->size()==128,"advert path cache evicts oldest non-refreshed entry");
        key[1]=0;check(cache->get(key,out) && out.received_us==500,"advert path refresh retains latest observation");
        key[31]=1;check(!cache->get(key,out),"advert path uses complete public key");
        cache->~Cache();heap_caps_free(memory);
    }
    void poll_again(int64_t now){ scheduler::request_deadline(now+100000); }
    IdentityResult verify_identity(const IdentityInfo &info){
        IdentityResult result{};
        if(!info.valid) return result;
        char hex[65]{};
        for(size_t i=0;i<32;++i) std::snprintf(hex+i*2,3,"%02X",unsigned(info.public_key[i]));
        ESP_LOGI(tag,"Identity %s public=%s",info.created_on_boot?"created":"loaded",hex);
        mesh::LocalIdentity local;
        const auto err=storage::load_identity(local); // read-only NVS verification, independent copy
        result.matches=err==ESP_OK && std::memcmp(local.pub_key,info.public_key,32)==0;
        if(result.matches){
            ESP_LOGI(tag,"Identity fixture: signature verification");
            constexpr uint8_t message[]={0x4d,0x43,0x34,0x34};
            uint8_t sig[SIGNATURE_SIZE]{};
            local.sign(sig,message,sizeof(message));
            result.signature=local.verify(sig,message,sizeof(message));
            ESP_LOGI(tag,"Identity fixture: shared-secret verification");
            FixtureRng test_rng;
            mesh::LocalIdentity peer(&test_rng);
            uint8_t first[32]{},second[32]{};
            local.calcSharedSecret(first,peer.pub_key); peer.calcSharedSecret(second,local.pub_key);
            uint8_t nonzero=0; for(auto byte:first) nonzero|=byte;
            result.shared_secret=nonzero!=0 && std::memcmp(first,second,32)==0;
            std::memcpy(result.peer_public_key,peer.pub_key,32);
            meshcore_port::crypto::wipe(first,sizeof(first)); meshcore_port::crypto::wipe(second,sizeof(second));
            meshcore_port::crypto::wipe(&peer,sizeof(peer));
            meshcore_port::crypto::wipe(sig,sizeof(sig));
        }
        meshcore_port::crypto::wipe(&local,sizeof(local));
        return result;
    }
    void identity_worker(void *){
        // Request and semaphore have static lifetime, including on fixture timeout.
        // Publish only booleans and the fixture peer's public key; no secrets.
        identity_result=verify_identity(identity_request);
        if(identity_result.matches && identity_result.signature && identity_result.shared_secret){
            advert_result=verify_signed_adverts();
            ESP_LOGI("ADVERT_TEST","FINISHED passed=%u failed=%u (isolated; no RF or SD access)",advert_result.passed,advert_result.failed);
            message_result=verify_messages();
            ESP_LOGI("MESSAGE_TEST","FINISHED passed=%u failed=%u (isolated; no RF or SD access)",message_result.passed,message_result.failed);
            inbox_result=verify_inbox();
            ESP_LOGI("INBOX_TEST","FINISHED passed=%u failed=%u (isolated; no RF or SD access)",inbox_result.passed,inbox_result.failed);
            sync_result=verify_sync();
            ESP_LOGI("SYNC_TEST","FINISHED passed=%u failed=%u (isolated; no RF, SD or BLE access)",sync_result.passed,sync_result.failed);
        }
        ESP_LOGI(tag,"Identity fixture stack free=%lu bytes (allocated=%lu bytes)",
            static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)),
            static_cast<unsigned long>(identity_stack_bytes));
        xSemaphoreGive(identity_done);
        scheduler::wake();
        vTaskDelete(nullptr); // FreeRTOS idle task reclaims the temporary stack/TCB.
    }
    bool start_identity_verification(const IdentityInfo &info){
        identity_request=info;
        identity_done=xSemaphoreCreateBinaryStatic(&identity_done_storage);
        if(!identity_done) return false;
        // ESP-IDF xTaskCreate takes stack size in bytes and uses internal RAM.
        return xTaskCreate(identity_worker,"VerifyIdentity",identity_stack_bytes,nullptr,
            tskIDLE_PRIORITY+1,nullptr)==pdPASS;
    }
    bool restored_dataset(const StorageStatus &s){
        ContactRecord c{}; ChannelInfo ch{};NodeSettings settings{};
        return get_settings(settings) && settings.message_retention_seconds==3600 && get_inbox_status().retention_seconds==3600 && s.contact_count==1 && s.channel_count==2 &&
            get_contact(0,s.contact_revision,c) && std::memcmp(c.public_key,contact.public_key,32)==0 &&
            std::strcmp(c.name,"MC44-Contact")==0 && c.gps_lat==-123456 && c.lastmod==42 &&
            get_channel(3,s.channel_revision,ch) && ch.used && std::strcmp(ch.name,channel_name)==0;
    }
    esp_err_t issue_step(){
        switch(step){
            case 0: return set_settings(updated);
            case 1: return set_message_retention(3600);
            case 2: return upsert_contact(contact);
            case 3: return delete_contact(contact.public_key);
            case 4: return upsert_contact(contact);
            case 5: return set_channel(3,channel);
            case 6: return delete_channel(3);
            case 7: return set_channel(3,channel);
            default: return ESP_ERR_INVALID_STATE;
        }
    }
    void verify_command(const StorageStatus &s){
        check(s.operation_result==ESP_OK,"owner command completed");
        if(s.operation_result!=ESP_OK){ finish(); return; }
        if(first_deadline<0) first_deadline=s.next_write_us;
        check(s.next_write_us==first_deadline && first_deadline>=0,"first dirty deadline retained");
        if(s.next_write_us!=first_deadline || first_deadline<0){ finish(); return; }
        ContactRecord c{}; ChannelInfo ch{}; NodeSettings settings{};
        switch(step){
            case 0: check(get_settings(settings) && std::strcmp(settings.node_name,marker)==0,"settings immediately visible in RAM"); break;
            case 1: {const auto inbox=get_inbox_status();check(get_settings(settings) && settings.message_retention_seconds==3600 && inbox.retention_seconds==3600 && inbox.last_operation==InboxOperation::set_retention && inbox.operation_result==ESP_OK,"retention command updates settings and repository");break;}
            case 2: case 4: check(s.contact_count==1 && get_contact(0,s.contact_revision,c) && std::memcmp(c.public_key,contact.public_key,32)==0,"contact added in RAM"); break;
            case 3: check(s.contact_count==0 && !get_contact(0,s.contact_revision,c),"contact removed in RAM"); break;
            case 5: case 7: check(get_channel(3,s.channel_revision,ch) && ch.used && std::strcmp(ch.name,channel_name)==0,"stable channel slot set in RAM"); break;
            case 6: check(get_channel(3,s.channel_revision,ch) && !ch.used,"channel removed in RAM"); break;
            default: break;
        }
        ++step;
        phase=step==8?Phase::wait_batch:Phase::issue;
    }
    void verification_loop(){
        if(phase==Phase::finished) return;
        const auto now=scheduler::now_us();
        if(limit==0) limit=now+60000000;
        if(now>limit){ check(false,"verification deadline"); finish(); return; }
        if(phase==Phase::startup){
            const auto state=get_status();
            if(state.state==State::fault){ check(false,"identity/worker initialization"); finish(); return; }
            if(state.state!=State::ready){ poll_again(now); return; }
            const bool started=start_identity_verification(get_identity());
            check(started,"temporary identity verification task created");
            if(!started){ finish(); return; }
            phase=Phase::identity_pending;
        }else if(phase==Phase::identity_pending){
            // Nonblocking: Main continues servicing layer loops during crypto.
            if(xSemaphoreTake(identity_done,0)!=pdTRUE){ poll_again(now); return; }
            check(identity_result.matches,"public identity matches committed NVS record");
            if(identity_result.matches){
                check(identity_result.signature,"NVS identity signs and verifies");
                check(identity_result.shared_secret,"derived shared secrets agree (not persisted)");
            }
            if(!identity_result.matches || !identity_result.signature || !identity_result.shared_secret){ finish(); return; }
            check(advert_result.failed==0 && advert_result.passed==advert_check_count,"isolated signed-advertisement verification (see ADVERT_TEST)");
            if(advert_result.failed || advert_result.passed!=advert_check_count){finish();return;}
            check(message_result.failed==0 && message_result.passed==message_check_count,"isolated encrypted messaging verification (see MESSAGE_TEST)");
            if(message_result.failed || message_result.passed!=message_check_count){finish();return;}
            check(inbox_result.failed==0 && inbox_result.passed==inbox_check_count,"isolated message repository verification (see INBOX_TEST)");
            if(inbox_result.failed || inbox_result.passed!=inbox_check_count){finish();return;}
            check(sync_result.failed==0 && sync_result.passed==sync_check_count,"isolated synchronization verification (see SYNC_TEST)");
            if(sync_result.failed || sync_result.passed!=sync_check_count){finish();return;}
            std::memcpy(contact.public_key,identity_result.peer_public_key,32);
            const auto state=get_status();
            const auto s=get_storage_status();
            const auto info=identity_request;
            check(state.runtime_psram_bytes>0,"explicit PSRAM runtime allocation");
            if(!s.loaded){
                check(info.valid && !is_ready() && !get_companion_status().active && get_radio_status().state==RadioState::off &&
                    start_radio()==ESP_ERR_INVALID_STATE && start_companion()==ESP_ERR_INVALID_STATE && set_settings(NodeSettings{})==ESP_ERR_INVALID_STATE,
                    "identity retained; missing/unreadable SD prevents radio, BLE and edits");
                ESP_LOGI(tag,"SD unavailable (%s); insert card and reboot or use reload_storage()",esp_err_to_name(s.last_error));
                finish(); return;
            }
            check(is_ready(),"dataset ready after automatic startup attempts");
            check(state.engine.initialized && state.engine.advertisements_ready && state.engine.last_error==ESP_OK && state.engine.messaging_ready && state.engine.inbox_capacity==1000,
                "native BaseChatMesh advertisement and messaging engine initialized");
            check(state.engine.contact_count==s.contact_count && state.engine.channel_count==s.channel_count,
                "native authoritative contact/channel counts match storage");
            check(state.engine.psram_bytes>0 && state.engine.pool_capacity==32 && state.engine.pool_free<=state.engine.pool_capacity &&
                state.engine.pool_invalid_operations==0 && state.engine.blocked_tx==0,"native engine and live packet pool invariants");
            verify_engine_pool();
            verify_advert_cache();
            check(get_radio_status().state==RadioState::receiving,"automatic continuous RX startup");
            check(get_companion_status().active,"automatic Bluetooth request");
            check(get_settings(updated),"settings snapshot available");
            const auto inbox=get_inbox_status();
            check(inbox.ready && inbox.capacity==1000 && inbox.count<=inbox.capacity && inbox.conversation_count<=inbox.count &&
                inbox.unread_count<=inbox.count && inbox.unsynced_count<=inbox.count && inbox.retention_seconds==updated.message_retention_seconds,
                "public inbox status and loaded retention preference");
            MessageInfo one{};size_t written=0;
            check(!get_message(0,one) && !get_messages(ConversationId{},0,&one,message_page_capacity+1,inbox.revision,written) && written==0 &&
                mark_message_read(0)==ESP_ERR_INVALID_ARG && set_message_retention(0)==ESP_ERR_INVALID_ARG,"public inbox invalid ID/page/retention guards");
            check(get_radio_status().profile_selected,"persisted/default radio profile selected");
            std::strcpy(contact.name,"MC44-Contact"); contact.gps_lat=-123456; contact.lastmod=42;
            std::strcpy(channel.name,channel_name); channel.key_length=16;
            for(size_t i=0;i<16;++i) channel.secret[i]=uint8_t(0x20+i);
            if(std::strcmp(updated.node_name,marker)==0){
                check(restored_dataset(s) && s.dirty_files==0,"saved settings, contact and channel restored");
                finish(); return;
            }
            if(!exercise_writes){ ESP_LOGI(tag,"Read-only checks complete; write fixture disabled"); finish(); return; }
            if(storage_config::write_interval_seconds<5 || storage_config::write_interval_seconds>60){
                ESP_LOGW(tag,"Use a 5..60 second compile-time batch interval for the disposable write fixture"); finish(); return;
            }
            ChannelInfo public_ch{};
            if(std::strcmp(updated.node_name,"MeshCore Watch")!=0 || s.contact_count!=0 || s.channel_count!=1 ||
               !get_channel(0,s.channel_revision,public_ch) || !public_ch.used || std::strcmp(public_ch.name,"Public")!=0){
                ESP_LOGW(tag,"Non-default dataset detected; write fixture skipped. Use a disposable SD card."); finish(); return;
            }
            // Explicit opt-in; fixture does not request TX. Keep peer auto-add disabled.
            std::strcpy(updated.node_name,marker); updated.share_position=false;
            first_deadline=s.next_write_us; batches_before=s.batches_attempted;
            rx_before=get_radio_status().packets_received;
            if(get_radio_status().state!=RadioState::receiving){check(false,"continuous RX before SD batch");finish();return;}
            phase=Phase::issue;
            limit=now+(int64_t(storage_config::write_interval_seconds)+60)*1000000;
        }else if(phase==Phase::issue){
            previous_revision=get_storage_status().operation_revision;
            if(issue_step()!=ESP_OK){ check(false,"owner command accepted"); finish(); return; }
            phase=Phase::wait_command;
        }else if(phase==Phase::wait_command){
            const auto s=get_storage_status();
            if(s.operation_revision!=previous_revision){
                // The retention command publishes both storage and inbox completion.
                if(step==1 && get_inbox_status().last_operation!=InboxOperation::set_retention){poll_again(now);return;}
                verify_command(s);
            }
        }else if(phase==Phase::wait_batch){
            const auto s=get_storage_status();
            if(s.batches_attempted>batches_before && s.dirty_files==0 && !s.release_pending){
                check(s.batches_attempted==batches_before+1 && s.batches_succeeded>0 && s.last_error==ESP_OK && s.cleanup_error==ESP_OK,"one shared SD batch committed all dirty files and released card");
                check(restored_dataset(s),"dataset retained in RAM after flush");
                const auto r=get_radio_status();
                check(r.state==RadioState::receiving,"RX remains active across SD save");
                ESP_LOGI(tag,"RX observed=%lu (traffic between startup and batch; not simultaneous contention proof)",static_cast<unsigned long>(r.packets_received-rx_before));
                ESP_LOGI(tag,"Reset with the same SD card to verify persistence; compare the public identity above");
                finish(); return;
            }
        }
        if(phase!=Phase::finished) poll_again(now);
    }
#ifdef MESHCORE_VERIFY_LIVE_SYNC
    // Finite interactive verification; Main owns the sequence, MeshCore owns
    // all actual RX, inbox and transport mutations. No SD edits or RF TX.
    void live_sync_monitor(){
        constexpr char live_tag[]="LIVE_SYNC_TEST";
        constexpr int64_t phase_timeout=120000000;
        enum class Stage { start, connected, submit, pending, first_sync, disconnect,
                           reconnect, offline_sync, disconnect_again, reconnect_again, settle, done };
        static Stage stage=Stage::start;
        static int64_t due=0,settle_due=0;
        static uint8_t step=1;
        static uint32_t previous=0,frames_before=0;
        static uint64_t ids[3]{};
        // Static scratch avoids consuming the small remaining Main stack.
        static MessageInfo msg{};
        if(stage==Stage::done || phase!=Phase::finished)return;
        const auto now=scheduler::now_us();const auto c=get_companion_status();
        auto move=[&](Stage next){stage=next;due=now+phase_timeout;};
        auto fail=[&](const char *why){ESP_LOGE(live_tag,"FAIL: %s; no more test messages will be generated",why);stage=Stage::done;};
        auto retained=[&](unsigned i,bool synced){
            return ids[i] && get_message(ids[i],msg) && msg.kind==MessageKind::channel &&
                !msg.outgoing && !msg.watch_read && msg.companion_synced==synced &&
                !std::strncmp(msg.text,"MC465-Test: ",12);
        };
        if(stage!=Stage::start && now>=due){fail("phase timed out (120 seconds)");return;}
        switch(stage){
        case Stage::start:
            if(failed || exercise_writes){fail("read-only startup checks did not pass");break;}
            ESP_LOGI(live_tag,"Connect the official app; open its configured Public channel. Three local-only test messages will be generated.");
            move(Stage::connected);break;
        case Stage::connected:
            if(c.ready && c.frames_received>=2){step=1;move(Stage::submit);}break;
        case Stage::submit:
            if((step==1 && !c.ready) || (step!=1 && c.connected)){fail("connection changed before injection");break;}
            previous=verification::live_sync_result().revision;
            if(verification::inject_public_message(step,due)==ESP_OK)stage=Stage::pending;
            break;
        case Stage::pending:{
            const auto result=verification::live_sync_result();if(result.revision==previous)break;
            if(result.step!=step){fail("unexpected owner completion");break;}
            if(result.result==ESP_ERR_INVALID_STATE && !result.message_id){stage=Stage::submit;break;} // busy RF; bounded by original phase deadline
            if(result.result!=ESP_OK || !result.message_id){
                ESP_LOGE(live_tag,"Injection step %u failed: %s",unsigned(step),esp_err_to_name(result.result));
                fail("requires an existing official Public key, valid time and idle receiver");break;
            }
            ids[step-1]=result.message_id;
            if(!get_message(result.message_id,msg) || msg.kind!=MessageKind::channel || msg.outgoing || msg.watch_read){fail("injected record not retained unread");break;}
            ESP_LOGI(live_tag,"Injected step %u id=%llu text=%s (RF bypassed)",unsigned(step),static_cast<unsigned long long>(result.message_id),msg.text);
            if(step==1){move(Stage::first_sync);break;}
            if(c.connected || msg.companion_synced){fail("app reconnected before both offline injections completed");break;}
            if(step==2){step=3;move(Stage::submit);break;}
            ESP_LOGI(live_tag,"PASS: both offline records retained unsynchronized. Reconnect smartphone now.");move(Stage::reconnect);break;
        }
        case Stage::first_sync:
            if(retained(0,true)){
                ESP_LOGI(live_tag,"PASS: connected message submitted and marked; watch unread preserved. Confirm Connected 1 appears in app, then disconnect smartphone and leave it disconnected.");
                move(Stage::disconnect);
            }break;
        case Stage::disconnect:
            if(!c.connected){step=2;move(Stage::submit);}break;
        case Stage::reconnect:
            if(c.ready)move(Stage::offline_sync);
            break;
        case Stage::offline_sync:
            if(retained(1,true) && retained(2,true)){
                ESP_LOGI(live_tag,"PASS: both offline records submitted after reconnect and remain unread. Confirm Offline 2 and Offline 3 appear in order; disconnect once more.");
                move(Stage::disconnect_again);
            }break;
        case Stage::disconnect_again:
            if(!c.connected){frames_before=c.frames_received;ESP_LOGI(live_tag,"Reconnect again; no new fixture message will be generated.");move(Stage::reconnect_again);}break;
        case Stage::reconnect_again:
            if(c.ready && c.frames_received!=frames_before){settle_due=now+5000000;move(Stage::settle);}break;
        case Stage::settle:
            if(!c.ready){fail("disconnected during final check");break;}
            if(now>=settle_due){
                if(!retained(0,true) || !retained(1,true) || !retained(2,true)){fail("retained synchronized records changed");break;}
                ESP_LOGI(live_tag,"FINISHED: watch-side checks passed; confirm all three named messages appear exactly once in official app. No physical RF RX or phone-side save acknowledgement tested.");stage=Stage::done;
            }break;
        case Stage::done:break;
        }
        // Only during this finite opt-in fixture. No permanent task or deadline.
        if(stage!=Stage::done)scheduler::request_deadline(now+250000);
    }
#endif

    // Pairing PIN display and observation are confined to this alternate entry
    // point. On battery, do not add periodic deadlines just for diagnostics.
    void companion_monitor(){
        namespace ble=hardware::bluetooth;
        constexpr char ble_tag[]="BLE_TEST";
        static uint32_t previous_pin=0,previous_generation=UINT32_MAX,previous_received=UINT32_MAX,previous_submitted=UINT32_MAX;
        static bool previous_ready=false,previous_advertising=false,previous_active=false,have_usb=false,last_usb=false;
        static int64_t next_summary=0;
        const auto now=scheduler::now_us();const auto link=ble::get_status();const auto c=get_companion_status();
        const auto b=hardware::axp2101::get_battery_state();const bool usb=!b.valid||b.charger_connected;
        if(link.active_pairing_pin && link.active_pairing_pin!=previous_pin)
            ESP_LOGI(ble_tag,"Verification pairing PIN: %06lu",static_cast<unsigned long>(link.active_pairing_pin));
        previous_pin=link.active_pairing_pin;
        if(c.connection_generation!=previous_generation||c.ready!=previous_ready||c.advertising!=previous_advertising||c.active!=previous_active){
            ESP_LOGI(ble_tag,"active=%u advertising=%u connected=%u authenticated=%u ready=%u MTU=%u generation=%lu",unsigned(c.active),unsigned(c.advertising),unsigned(c.connected),unsigned(c.authenticated),unsigned(c.ready),unsigned(c.mtu),static_cast<unsigned long>(c.connection_generation));
            if(c.advertising||c.ready)ESP_LOGI(ble_tag,"Link memory: internal free=%u largest=%u PSRAM free=%u",unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)));
            previous_generation=c.connection_generation;previous_ready=c.ready;previous_advertising=c.advertising;previous_active=c.active;
        }
        if(now>=next_summary && (c.frames_received!=previous_received||c.transport_tx_submitted!=previous_submitted)){
            const auto s=get_storage_status();const auto r=get_radio_status();
            ESP_LOGI(ble_tag,"RX commands=%lu responses queued=%lu submitted=%lu failures=%lu/%lu; contacts=%u channels=%u dirty=0x%02x raw LoRa RX=%lu",
                static_cast<unsigned long>(c.frames_received),static_cast<unsigned long>(c.responses_queued),static_cast<unsigned long>(c.transport_tx_submitted),
                static_cast<unsigned long>(c.responses_failed),static_cast<unsigned long>(c.transport_tx_failed),unsigned(s.contact_count),unsigned(s.channel_count),unsigned(s.dirty_files),static_cast<unsigned long>(r.packets_received));
            previous_received=c.frames_received;previous_submitted=c.transport_tx_submitted;next_summary=now+1000000;
        }
        static uint32_t previous_engine_rx=UINT32_MAX,previous_engine_invalid=UINT32_MAX,previous_engine_revision=UINT32_MAX;
        static int64_t next_engine_summary=0;
        static uint32_t previous_tx=UINT32_MAX,previous_rejected=UINT32_MAX,previous_drops=UINT32_MAX;
        const auto e=get_status().engine;
        const uint32_t tx_change=e.adverts_queued+e.adverts_sent+e.adverts_failed+e.messages_queued+e.messages_sent+e.messages_failed+e.acks_matched+e.ack_timeouts;
        if(now>=next_engine_summary && (e.valid_rx!=previous_engine_rx || e.malformed_rx!=previous_engine_invalid || e.dataset_revision!=previous_engine_revision ||
            tx_change!=previous_tx || e.adverts_rejected!=previous_rejected || e.discovery_dropped!=previous_drops)){
            ESP_LOGI("ENGINE_TEST","initialized=%u adverts=%u messaging=%u rev=%lu contacts=%u channels=%u valid=%lu duplicate=%lu malformed=%lu pool_free=%u high=%u exhausted=%lu invalid=%lu blocked_tx=%lu",
                unsigned(e.initialized),unsigned(e.advertisements_ready),unsigned(e.messaging_ready),static_cast<unsigned long>(e.dataset_revision),unsigned(e.contact_count),unsigned(e.channel_count),
                static_cast<unsigned long>(e.valid_rx),static_cast<unsigned long>(e.duplicate_rx),static_cast<unsigned long>(e.malformed_rx),unsigned(e.pool_free),unsigned(e.pool_high_water),
                static_cast<unsigned long>(e.pool_exhaustions),static_cast<unsigned long>(e.pool_invalid_operations),static_cast<unsigned long>(e.blocked_tx));
            ESP_LOGI("ENGINE_TEST","advert_rx=%lu rejected=%lu queued=%lu sent=%lu failed=%lu paths=%u discovery_dropped=%lu",
                static_cast<unsigned long>(e.adverts_accepted),static_cast<unsigned long>(e.adverts_rejected),static_cast<unsigned long>(e.adverts_queued),static_cast<unsigned long>(e.adverts_sent),static_cast<unsigned long>(e.adverts_failed),unsigned(e.advert_paths),static_cast<unsigned long>(e.discovery_dropped));
            ESP_LOGI("ENGINE_TEST","message_rx=%lu msg_dup=%lu rejected=%lu queued=%lu sent=%lu failed=%lu acked=%lu timeout=%lu inbox=%u/%u evicted=%lu unsynced_evicted=%lu confirmation_dropped=%lu",
                static_cast<unsigned long>(e.messages_received),static_cast<unsigned long>(e.message_duplicates),static_cast<unsigned long>(e.messages_rejected),
                static_cast<unsigned long>(e.messages_queued),static_cast<unsigned long>(e.messages_sent),static_cast<unsigned long>(e.messages_failed),
                static_cast<unsigned long>(e.acks_matched),static_cast<unsigned long>(e.ack_timeouts),unsigned(e.inbox_count),unsigned(e.inbox_capacity),
                static_cast<unsigned long>(e.inbox_evictions),static_cast<unsigned long>(e.inbox_unsynced_evictions),static_cast<unsigned long>(e.confirmation_dropped));
            previous_engine_rx=e.valid_rx;previous_engine_invalid=e.malformed_rx;previous_engine_revision=e.dataset_revision;
            previous_tx=tx_change;previous_rejected=e.adverts_rejected;previous_drops=e.discovery_dropped;next_engine_summary=now+1000000;
        }
        static uint32_t prev_sync_submitted=UINT32_MAX,prev_sync_marked=UINT32_MAX,prev_sync_missing=UINT32_MAX,prev_sync_aborted=UINT32_MAX,prev_waiting=UINT32_MAX;
        if(c.sync_submitted!=prev_sync_submitted || c.sync_marked!=prev_sync_marked || c.sync_missing!=prev_sync_missing || c.sync_aborted!=prev_sync_aborted || c.waiting_submitted!=prev_waiting){
            ESP_LOGI("SYNC_TEST","submitted=%lu marked=%lu missing=%lu aborted=%lu waiting=%lu",
                static_cast<unsigned long>(c.sync_submitted),static_cast<unsigned long>(c.sync_marked),static_cast<unsigned long>(c.sync_missing),
                static_cast<unsigned long>(c.sync_aborted),static_cast<unsigned long>(c.waiting_submitted));
            prev_sync_submitted=c.sync_submitted;prev_sync_marked=c.sync_marked;prev_sync_missing=c.sync_missing;prev_sync_aborted=c.sync_aborted;prev_waiting=c.waiting_submitted;
        }
        static uint32_t previous_inbox_revision=UINT32_MAX;static bool previous_inbox_ready=false;
        const auto inbox=get_inbox_status();
        if(inbox.revision!=previous_inbox_revision || inbox.ready!=previous_inbox_ready){
            ESP_LOGI("INBOX_TEST","ready=%u revision=%lu count=%u conversations=%u unread=%u unsynced=%u new=%lu expired=%lu evicted=%lu retention=%lu next_expiry_us=%lld drops=%lu/%lu",
                unsigned(inbox.ready),static_cast<unsigned long>(inbox.revision),unsigned(inbox.count),unsigned(inbox.conversation_count),unsigned(inbox.unread_count),unsigned(inbox.unsynced_count),
                static_cast<unsigned long>(inbox.new_messages),static_cast<unsigned long>(inbox.expired),static_cast<unsigned long>(inbox.evictions),static_cast<unsigned long>(inbox.retention_seconds),
                static_cast<long long>(inbox.next_expiry_us),static_cast<unsigned long>(inbox.received_event_drops),static_cast<unsigned long>(inbox.changed_event_drops));
            previous_inbox_revision=inbox.revision;previous_inbox_ready=inbox.ready;
        }
        if(b.valid&&(!have_usb||usb!=last_usb)){
            if(usb){
                ESP_LOGI(ble_tag,"USB/VBUS present; wake mask=0x%08lx; internal free=%u largest=%u PSRAM free=%u",
                    static_cast<unsigned long>(esp_sleep_get_wakeup_causes()),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),
                    unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)));
#if CONFIG_PM_PROFILING
                // ESP-IDF reports successful and rejected automatic sleep counts.
                esp_pm_dump_locks(stdout);
#else
                ESP_LOGI(ble_tag,"PM profiling disabled; enable CONFIG_PM_PROFILING for actual sleep counts");
#endif
            }
            have_usb=true;last_usb=usb;
        }
#ifdef MESHCORE_VERIFY_BLE_RESTART
        static unsigned restart_phase=0;static uint32_t revision=0;
        if(phase==Phase::finished && failed==0 && !exercise_writes){
            if(restart_phase==0&&c.ready&&c.frames_received>=2){
                revision=c.operation_revision;if(stop_companion()==ESP_OK)restart_phase=1;
            }else if(restart_phase==1&&c.operation_revision!=revision){
                const bool stopped=c.operation_result==ESP_OK&&!c.active&&get_radio_status().state==RadioState::receiving;
                ESP_LOGI(ble_tag,"%s: stop companion independently of LoRa",stopped?"PASS":"FAIL");
                revision=c.operation_revision;restart_phase=stopped&&start_companion()==ESP_OK?2:4;
            }else if(restart_phase==2&&c.operation_revision!=revision){
                const bool started=c.operation_result==ESP_OK&&c.active&&get_radio_status().state==RadioState::receiving;
                ESP_LOGI(ble_tag,"%s: restart companion independently of LoRa; reconnect from app",started?"PASS":"FAIL");restart_phase=started?3:4;
            }else if(restart_phase==3&&c.ready){ESP_LOGI(ble_tag,"PASS: authenticated subscribed link after restart");restart_phase=4;}
        }
#endif
        if(usb)scheduler::request_deadline(now+250000);
    }

}
extern "C" void app_main(){
    core::init(); hardware::init(); meshcore::init(); services::init(); watch_ui::init();
    while(true){
        hardware::loop(); meshcore::loop(); services::loop(); watch_ui::loop();
        verification_loop(); companion_monitor();
#ifdef MESHCORE_VERIFY_LIVE_SYNC
        live_sync_monitor();
#endif
        core::loop();
    }
}
