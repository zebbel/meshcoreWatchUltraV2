// Optional alternative Main entry point. Excluded from the ordinary build.
// This file is retained; no fixture hooks in the production components.
#include "core.h"
#include "hardware.h"
#include "MeshCoreApp.h"
#include "PacketPool.h"
#include "AdvertCache.h"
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
        ContactRecord c{}; ChannelInfo ch{};
        return s.contact_count==1 && s.channel_count==2 &&
            get_contact(0,s.contact_revision,c) && std::memcmp(c.public_key,contact.public_key,32)==0 &&
            std::strcmp(c.name,"MC44-Contact")==0 && c.gps_lat==-123456 && c.lastmod==42 &&
            get_channel(3,s.channel_revision,ch) && ch.used && std::strcmp(ch.name,channel_name)==0;
    }
    esp_err_t issue_step(){
        switch(step){
            case 0: return set_settings(updated);
            case 1: return upsert_contact(contact);
            case 2: return delete_contact(contact.public_key);
            case 3: return upsert_contact(contact);
            case 4: return set_channel(3,channel);
            case 5: return delete_channel(3);
            case 6: return set_channel(3,channel);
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
            case 1: case 3: check(s.contact_count==1 && get_contact(0,s.contact_revision,c) && std::memcmp(c.public_key,contact.public_key,32)==0,"contact added in RAM"); break;
            case 2: check(s.contact_count==0 && !get_contact(0,s.contact_revision,c),"contact removed in RAM"); break;
            case 4: case 6: check(get_channel(3,s.channel_revision,ch) && ch.used && std::strcmp(ch.name,channel_name)==0,"stable channel slot set in RAM"); break;
            case 5: check(get_channel(3,s.channel_revision,ch) && !ch.used,"channel removed in RAM"); break;
            default: break;
        }
        ++step;
        phase=step==7?Phase::wait_batch:Phase::issue;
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
            check(state.engine.initialized && state.engine.advertisements_ready && state.engine.last_error==ESP_OK && !state.engine.messaging_ready,
                "native BaseChatMesh advertisement engine initialized");
            check(state.engine.contact_count==s.contact_count && state.engine.channel_count==s.channel_count,
                "native authoritative contact/channel counts match storage");
            check(state.engine.psram_bytes>0 && state.engine.pool_capacity==32 && state.engine.pool_free==32 &&
                state.engine.pool_invalid_operations==0 && state.engine.blocked_tx==0,"native engine and idle packet pool status");
            verify_engine_pool();
            verify_advert_cache();
            check(get_radio_status().state==RadioState::receiving,"automatic continuous RX startup");
            check(get_companion_status().active,"automatic Bluetooth request");
            check(get_settings(updated),"settings snapshot available");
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
            if(s.operation_revision!=previous_revision) verify_command(s);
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
        const uint32_t tx_change=e.adverts_queued+e.adverts_sent+e.adverts_failed;
        if(now>=next_engine_summary && (e.valid_rx!=previous_engine_rx || e.malformed_rx!=previous_engine_invalid || e.dataset_revision!=previous_engine_revision ||
            tx_change!=previous_tx || e.adverts_rejected!=previous_rejected || e.discovery_dropped!=previous_drops)){
            ESP_LOGI("ENGINE_TEST","initialized=%u adverts=%u messaging=%u rev=%lu contacts=%u channels=%u valid=%lu duplicate=%lu malformed=%lu pool_free=%u high=%u exhausted=%lu invalid=%lu blocked_tx=%lu",
                unsigned(e.initialized),unsigned(e.advertisements_ready),unsigned(e.messaging_ready),static_cast<unsigned long>(e.dataset_revision),unsigned(e.contact_count),unsigned(e.channel_count),
                static_cast<unsigned long>(e.valid_rx),static_cast<unsigned long>(e.duplicate_rx),static_cast<unsigned long>(e.malformed_rx),unsigned(e.pool_free),unsigned(e.pool_high_water),
                static_cast<unsigned long>(e.pool_exhaustions),static_cast<unsigned long>(e.pool_invalid_operations),static_cast<unsigned long>(e.blocked_tx));
            ESP_LOGI("ENGINE_TEST","advert_rx=%lu rejected=%lu queued=%lu sent=%lu failed=%lu paths=%u discovery_dropped=%lu",
                static_cast<unsigned long>(e.adverts_accepted),static_cast<unsigned long>(e.adverts_rejected),static_cast<unsigned long>(e.adverts_queued),static_cast<unsigned long>(e.adverts_sent),static_cast<unsigned long>(e.adverts_failed),unsigned(e.advert_paths),static_cast<unsigned long>(e.discovery_dropped));
            previous_engine_rx=e.valid_rx;previous_engine_invalid=e.malformed_rx;previous_engine_revision=e.dataset_revision;
            previous_tx=tx_change;previous_rejected=e.adverts_rejected;previous_drops=e.discovery_dropped;next_engine_summary=now+1000000;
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
        verification_loop(); companion_monitor(); core::loop();
    }
}
