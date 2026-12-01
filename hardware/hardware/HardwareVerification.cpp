// Optional alternative Main entry point. Excluded from the ordinary build.
// This file is retained; no fixture hooks in the production components.
#include "core.h"
#include "hardware.h"
#include "MeshCoreApp.h"
#include "PacketPool.h"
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
            check(state.engine.initialized && state.engine.last_error==ESP_OK && !state.engine.messaging_ready,
                "native BaseChatMesh initialized in passive mode");
            check(state.engine.contact_count==s.contact_count && state.engine.channel_count==s.channel_count,
                "native contact/channel projection matches the stored dataset");
            check(state.engine.psram_bytes>0 && state.engine.pool_capacity==32 && state.engine.pool_free==32 &&
                state.engine.pool_invalid_operations==0 && state.engine.blocked_tx==0,"native engine and idle packet pool status");
            verify_engine_pool();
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
            // Explicit opt-in; RX only. No raw or normal MeshCore transmission.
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
        const auto e=get_status().engine;
        if(now>=next_engine_summary && (e.valid_rx!=previous_engine_rx || e.malformed_rx!=previous_engine_invalid || e.dataset_revision!=previous_engine_revision)){
            ESP_LOGI("ENGINE_TEST","initialized=%u messaging=%u rev=%lu contacts=%u channels=%u valid=%lu duplicate=%lu malformed=%lu pool_free=%u high=%u exhausted=%lu invalid=%lu blocked_tx=%lu",
                unsigned(e.initialized),unsigned(e.messaging_ready),static_cast<unsigned long>(e.dataset_revision),unsigned(e.contact_count),unsigned(e.channel_count),
                static_cast<unsigned long>(e.valid_rx),static_cast<unsigned long>(e.duplicate_rx),static_cast<unsigned long>(e.malformed_rx),unsigned(e.pool_free),unsigned(e.pool_high_water),
                static_cast<unsigned long>(e.pool_exhaustions),static_cast<unsigned long>(e.pool_invalid_operations),static_cast<unsigned long>(e.blocked_tx));
            previous_engine_rx=e.valid_rx;previous_engine_invalid=e.malformed_rx;previous_engine_revision=e.dataset_revision;next_engine_summary=now+1000000;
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
