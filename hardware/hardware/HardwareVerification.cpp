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
#include "AdvancedFrames.h"
#include "ScopeSelection.h"
#include "ScopeTransportCode.h"
#include "BinaryRepository.h"
#include "CliPacket.h"
#include "TransientPeer.h"
#include "PacketDataQueue.h"
#include "CompanionDataFrames.h"
#include "MessageSyncIndex.h"
#include "MessageSyncFrame.h"
#include "MessageSyncSession.h"
#include "SigningSession.h"
#include "NativeCli.h"
#include "LifecyclePreparation.h"
#include "ResetJournal.h"
#include "ResetIdentity.h"
#include "BondLedger.h"
#include "AXP2101PowerOff.h"
#include "ProtocolInfo.h"
#include "TelemetryFrames.h"
#include "ReceiveDelay.h"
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

#include "VerificationSuites.h"

namespace {
    using namespace meshcore;
    using namespace watch_verification;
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
    constexpr unsigned advert_check_count=16;
    AdvertResult advert_result{};
    constexpr unsigned message_check_count=15;
    AdvertResult message_result{};

    constexpr unsigned inbox_check_count=15;
    AdvertResult inbox_result{};
    constexpr unsigned sync_check_count=20;
    AdvertResult sync_result{};
    constexpr unsigned advanced_check_count=17;
    AdvertResult advanced_result{};
    constexpr unsigned protocol_check_count=20;
    AdvertResult protocol_result{};
    constexpr unsigned scope_check_count=10;
    AdvertResult scope_result{};
    constexpr unsigned data_check_count=38;
    AdvertResult data_result{};
    // Shared helper cases run on target and can be extracted for host checks.
    constexpr unsigned cli_check_count=28;
    AdvertResult cli_result{};
    constexpr unsigned local_check_count=17;
    AdvertResult local_result{};
    constexpr unsigned reset_check_count=17;
    AdvertResult reset_result{};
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
            advanced_result=verify_advanced();
            ESP_LOGI("ADVANCED_TEST","FINISHED passed=%u failed=%u (isolated; no RF, SD or BLE access)",advanced_result.passed,advanced_result.failed);
            scope_result=verify_scope();
            ESP_LOGI("SCOPE_TEST","FINISHED passed=%u failed=%u (isolated; no RF, SD or BLE access)",scope_result.passed,scope_result.failed);
            data_result=verify_data_helpers();const auto packet_result=verify_data_packets();
            data_result.passed+=packet_result.passed;data_result.failed+=packet_result.failed;
            ESP_LOGI("DATA_TEST","FINISHED passed=%u failed=%u (isolated; no RF, SD or BLE access)",data_result.passed,data_result.failed);
            cli_result=verify_cli_helpers();const auto cli_packets=verify_cli_packets();
            cli_result.passed+=cli_packets.passed;cli_result.failed+=cli_packets.failed;
            ESP_LOGI("CLI_TEST","FINISHED passed=%u failed=%u (isolated; no RF, SD or BLE access)",cli_result.passed,cli_result.failed);
            local_result=verify_local_services();
            ESP_LOGI("LOCAL_TEST","FINISHED passed=%u failed=%u (isolated; no RF, NVS writes, SD or BLE access)",local_result.passed,local_result.failed);
            reset_result=verify_reset_services();
            ESP_LOGI("RESET_TEST","FINISHED passed=%u failed=%u (isolated; no real reset, RF, SD, NVS, BLE or PMU access)",reset_result.passed,reset_result.failed);
            protocol_result=verify_protocol();
            ESP_LOGI("PROTOCOL_TEST","FINISHED passed=%u failed=%u (isolated; no RF, SD or BLE access; advertised=%u)",protocol_result.passed,protocol_result.failed,unsigned(companion::advertised_protocol));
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
            check(advanced_result.failed==0&&advanced_result.passed==advanced_check_count,"isolated advanced companion verification (see ADVANCED_TEST)");
            if(advanced_result.failed||advanced_result.passed!=advanced_check_count){finish();return;}
            check(scope_result.failed==0&&scope_result.passed==scope_check_count,"isolated flood scope verification (see SCOPE_TEST)");
            if(scope_result.failed||scope_result.passed!=scope_check_count){finish();return;}
            check(data_result.failed==0&&data_result.passed==data_check_count,"isolated data plane verification (see DATA_TEST)");
            if(data_result.failed||data_result.passed!=data_check_count){finish();return;}
            check(cli_result.failed==0&&cli_result.passed==cli_check_count,"isolated CLI and anonymous verification (see CLI_TEST)");
            if(cli_result.failed||cli_result.passed!=cli_check_count){finish();return;}
            check(local_result.failed==0&&local_result.passed==local_check_count,"isolated local services verification (see LOCAL_TEST)");
            if(local_result.failed||local_result.passed!=local_check_count){finish();return;}
            check(reset_result.failed==0&&reset_result.passed==reset_check_count,"isolated reset and shutdown verification (see RESET_TEST)");
            if(reset_result.failed||reset_result.passed!=reset_check_count){finish();return;}
            check(protocol_result.failed==0&&protocol_result.passed==protocol_check_count,"isolated protocol and telemetry verification (see PROTOCOL_TEST)");
            if(protocol_result.failed||protocol_result.passed!=protocol_check_count){finish();return;}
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
        static uint32_t prev_cli_rx=UINT32_MAX,prev_cli_tx=0,prev_cli_evicted=0;static size_t prev_cli_pending=0;static bool prev_anon=false;
        if(e.cli_received!=prev_cli_rx||e.cli_queued!=prev_cli_tx||e.cli_pending!=prev_cli_pending||e.cli_evictions!=prev_cli_evicted||e.anonymous_peer_active!=prev_anon){
            ESP_LOGI("CLI_TEST","rx=%lu tx_queued=%lu pending=%u evicted=%lu anonymous_peer=%u",static_cast<unsigned long>(e.cli_received),static_cast<unsigned long>(e.cli_queued),unsigned(e.cli_pending),static_cast<unsigned long>(e.cli_evictions),unsigned(e.anonymous_peer_active));
            prev_cli_rx=e.cli_received;prev_cli_tx=e.cli_queued;prev_cli_pending=e.cli_pending;prev_cli_evicted=e.cli_evictions;prev_anon=e.anonymous_peer_active;
        }
        static uint32_t prev_advanced_queued=UINT32_MAX,prev_advanced_completed=0,prev_advanced_timeouts=0,prev_advanced_cancelled=0,prev_advanced_failed=0,prev_keepalives=0,prev_keepalive_acks=0;
        static size_t prev_signed_adverts=0,prev_connections=0;
        if(e.advanced_queued!=prev_advanced_queued||e.advanced_completed!=prev_advanced_completed||e.advanced_timeouts!=prev_advanced_timeouts||e.advanced_cancelled!=prev_advanced_cancelled||e.advanced_tx_failed!=prev_advanced_failed||e.keepalives_queued!=prev_keepalives||e.keepalives_acked!=prev_keepalive_acks||e.signed_adverts!=prev_signed_adverts||e.active_connections!=prev_connections){
            ESP_LOGI("ADVANCED_TEST","queued=%lu completed=%lu timeouts=%lu cancelled=%lu tx_failed=%lu pending=%u signed_adverts=%u connections=%u keepalives=%lu/%lu",
                static_cast<unsigned long>(e.advanced_queued),static_cast<unsigned long>(e.advanced_completed),static_cast<unsigned long>(e.advanced_timeouts),static_cast<unsigned long>(e.advanced_cancelled),static_cast<unsigned long>(e.advanced_tx_failed),unsigned(e.advanced_pending),unsigned(e.signed_adverts),unsigned(e.active_connections),static_cast<unsigned long>(e.keepalives_queued),static_cast<unsigned long>(e.keepalives_acked));
            prev_advanced_queued=e.advanced_queued;prev_advanced_completed=e.advanced_completed;prev_advanced_timeouts=e.advanced_timeouts;prev_advanced_cancelled=e.advanced_cancelled;prev_advanced_failed=e.advanced_tx_failed;
            prev_keepalives=e.keepalives_queued;prev_keepalive_acks=e.keepalives_acked;prev_signed_adverts=e.signed_adverts;prev_connections=e.active_connections;
        }
        static uint32_t prev_data_received=UINT32_MAX,prev_data_evicted=0,prev_data_drops=0,prev_data_transport_drops=0,prev_data_tx=0;
        static size_t prev_binary_pending=0;
        if(e.binary_received!=prev_data_received||e.binary_pending!=prev_binary_pending||e.binary_evictions!=prev_data_evicted||e.data_push_dropped!=prev_data_drops||c.data_push_dropped!=prev_data_transport_drops||e.data_tx_queued!=prev_data_tx){
            ESP_LOGI("DATA_TEST","binary_rx=%lu pending=%u evicted=%lu push_dropped=%lu transport_dropped=%lu tx_queued=%lu tx_flood/direct=%lu/%lu",
                static_cast<unsigned long>(e.binary_received),unsigned(e.binary_pending),static_cast<unsigned long>(e.binary_evictions),static_cast<unsigned long>(e.data_push_dropped),static_cast<unsigned long>(c.data_push_dropped),static_cast<unsigned long>(e.data_tx_queued),static_cast<unsigned long>(e.tx_flood_completed),static_cast<unsigned long>(e.tx_direct_completed));
            prev_data_received=e.binary_received;prev_binary_pending=e.binary_pending;prev_data_evicted=e.binary_evictions;prev_data_drops=e.data_push_dropped;prev_data_transport_drops=c.data_push_dropped;prev_data_tx=e.data_tx_queued;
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
