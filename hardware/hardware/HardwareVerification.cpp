// Optional alternative Main entry point. Excluded from the ordinary build.
// This file is retained; no fixture hooks in the production components.
#include "core.h"
#include "hardware.h"
#include "MeshCoreApp.h"
#include "services.h"
#include "watch_ui.h"
#include "MeshIdentityStore.h"
#include "CryptoSupport.h"
#include "Scheduler.h"
#include "esp_log.h"
#include <cstring>
#include <cstdio>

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
    enum class Phase : uint8_t { startup, wait_radio, issue, wait_command, wait_batch, finished };
    Phase phase=Phase::startup;
    unsigned passed=0, failed=0, step=0;
    int64_t limit=0, first_deadline=-1;
    uint32_t previous_revision=0, batches_before=0, rx_before=0;
    ContactRecord contact{};
    NodeSettings updated{};
    ChannelConfig channel{};
    void check(bool result,const char *label){
        if(result){ ++passed; ESP_LOGI(tag,"PASS: %s",label); }
        else{ ++failed; ESP_LOGE(tag,"FAIL: %s",label); }
    }
    void finish(){
        phase=Phase::finished;
        ESP_LOGI(tag,"FINISHED passed=%u failed=%u; worker stack free=%lu bytes",passed,failed,
            static_cast<unsigned long>(get_status().stack_high_watermark_bytes));
    }
    void poll_again(int64_t now){ scheduler::request_deadline(now+100000); }
    bool verify_identity(const IdentityInfo &info){
        if(!info.valid) return false;
        char hex[65]{};
        for(size_t i=0;i<32;++i) std::snprintf(hex+i*2,3,"%02X",unsigned(info.public_key[i]));
        ESP_LOGI(tag,"Identity %s public=%s",info.created_on_boot?"created":"loaded",hex);
        mesh::LocalIdentity local;
        const auto err=storage::load_identity(local); // read-only NVS verification, independent copy
        bool result=err==ESP_OK && std::memcmp(local.pub_key,info.public_key,32)==0;
        if(result){
            constexpr uint8_t message[]={0x4d,0x43,0x34,0x34};
            uint8_t sig[SIGNATURE_SIZE]{};
            local.sign(sig,message,sizeof(message));
            check(local.verify(sig,message,sizeof(message)),"NVS identity signs and verifies");
            FixtureRng test_rng;
            mesh::LocalIdentity peer(&test_rng);
            uint8_t first[32]{},second[32]{};
            local.calcSharedSecret(first,peer.pub_key); peer.calcSharedSecret(second,local.pub_key);
            uint8_t nonzero=0; for(auto byte:first) nonzero|=byte;
            check(nonzero!=0 && std::memcmp(first,second,32)==0,"derived shared secrets agree (not persisted)");
            std::memcpy(contact.public_key,peer.pub_key,32);
            meshcore_port::crypto::wipe(first,sizeof(first)); meshcore_port::crypto::wipe(second,sizeof(second));
            meshcore_port::crypto::wipe(&peer,sizeof(peer));
            meshcore_port::crypto::wipe(sig,sizeof(sig));
        }
        meshcore_port::crypto::wipe(&local,sizeof(local));
        return result;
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
            if(!is_ready()){ poll_again(now); return; }
            const auto s=get_storage_status();
            const auto info=get_identity();
            check(verify_identity(info),"public identity matches committed NVS record");
            check(get_radio_status().state==RadioState::off,"radio off at production startup");
            if(!s.loaded){
                check(info.valid && start_radio()==ESP_ERR_INVALID_STATE && set_settings(NodeSettings{})==ESP_ERR_INVALID_STATE,
                    "identity retained; missing/unreadable SD prevents radio start and edits");
                ESP_LOGI(tag,"SD unavailable (%s); insert card and reboot or use reload_storage()",esp_err_to_name(s.last_error));
                finish(); return;
            }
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
            previous_revision=get_radio_status().operation_revision;
            if(start_radio()!=ESP_OK){ check(false,"RX start accepted"); finish(); return; }
            phase=Phase::wait_radio;
            limit=now+(int64_t(storage_config::write_interval_seconds)+60)*1000000;
        }else if(phase==Phase::wait_radio){
            const auto r=get_radio_status();
            if(r.operation_revision!=previous_revision){
                const bool receiving=r.operation_result==ESP_OK && r.state==RadioState::receiving;
                check(receiving,"continuous RX before SD batch");
                if(!receiving){ finish(); return; }
                phase=Phase::issue;
            }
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
}
extern "C" void app_main(){
    core::init(); hardware::init(); meshcore::init(); services::init(); watch_ui::init();
    while(true){
        hardware::loop(); meshcore::loop(); services::loop(); watch_ui::loop();
        verification_loop(); core::loop();
    }
}
