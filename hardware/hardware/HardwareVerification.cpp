#include "SX1262.h"
#include "SD.h"
#include "Scheduler.h"
#include "EventBus.h"
#include "esp_log.h"
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <sys/stat.h>

// Temporary manual target verification. Delete this file and reconfigure
// before committing production firmware. No RF transmissions or formatting.
namespace hardware::verification {
    namespace {
        constexpr const char *tag="SD_TEST";
        constexpr const char *a="VerificationA", *b="VerificationB";
        constexpr const char *dir="/sdcard/mcw_v2_verify";
        constexpr const char *file="/sdcard/mcw_v2_verify/probe.txt";
        constexpr const char *renamed="/sdcard/mcw_v2_verify/renamed.txt";
        void power_key(const events::PowerKeyShortPressed &){ ESP_LOGI("SX1262_TEST", "Regression event: PowerKeyShortPressed"); }
        bool check(bool ok,const char *label){ if(ok) ESP_LOGI(tag,"PASS: %s",label); else ESP_LOGE(tag,"FAIL: %s",label); return ok; }
        bool result(esp_err_t err,const char *label){ if(err!=ESP_OK) ESP_LOGE(tag,"%s: %s",label,esp_err_to_name(err)); return check(err==ESP_OK,label); }
        void files(){
            sd::Session session(a);
            if(!result(session.error(),"Session A")) return;
            { sd::Session nested(a); check(nested.ok(),"Nested session"); }
            { sd::Session denied(b); check(!denied.ok(),"Cross-consumer nested session rejected"); }
            check(sd::release(a)==ESP_ERR_INVALID_STATE,"Release inside session rejected");
            // Exclusive directory creation prevents overwriting pre-existing data.
            if(!check(mkdir(dir,0755)==0,"Create fresh verification directory (must not exist)")) return;
            FILE *f=fopen(file,"wb");
            bool ok=f!=nullptr;
            if(f){ ok=fwrite("hello",1,5,f)==5; if(fflush(f)!=0) ok=false; if(fsync(fileno(f))!=0) ok=false; if(fclose(f)!=0) ok=false; }
            check(ok,"Write, flush and sync");
            f=fopen(file,"ab"); ok=f!=nullptr;
            if(f){ ok=fwrite(" SD",1,3,f)==3; if(fclose(f)!=0) ok=false; }
            check(ok,"Append");
            f=fopen(file,"rb"); ok=f!=nullptr;
            if(f){ char bytes[9]{}; ok=fread(bytes,1,8,f)==8 && std::strcmp(bytes,"hello SD")==0 && fgetc(f)==EOF && !ferror(f); if(fclose(f)!=0) ok=false; }
            check(ok,"Read exact content");
            check(rename(file,renamed)==0,"Rename");
            // Only remove files in the newly created private test directory.
            if(unlink(renamed)!=0) unlink(file);
            check(rmdir(dir)==0,"Delete verification files and directory");
        }
        void exercise_sd(){
            if(!result(sd::request(a),"First request")) return;
            sd::CardInfo info{};
            if(result(sd::get_card_info(info),"Card info")) ESP_LOGI(tag,"Capacity %llu bytes, sector %lu, serial %08lx",(unsigned long long)info.capacity_bytes,(unsigned long)info.sector_size,(unsigned long)info.serial);
            check(sd::request(a)==ESP_ERR_INVALID_STATE && sd::get_consumer_count()==1,"Duplicate request rejected");
            { sd::Session denied("NotRegistered"); check(!denied.ok(),"Unregistered session rejected"); }
            const bool second=result(sd::request(b),"Second request");
            check(sd::get_consumer_count()==(second?2u:1u),"Consumer count");
            sd::log_consumers();
            files();
            result(sd::release(a),"Release A");
            check(sd::release(a)==ESP_ERR_INVALID_STATE,"Unmatched release rejected");
            if(second){
                check(sd::get_state()==sd::State::mounted && sd::get_consumer_count()==1,"B keeps card mounted");
                { sd::Session session(b); check(session.ok(),"B session after A release"); }
                result(sd::release(b),"Last release");
            }
            check(sd::get_state()==sd::State::off && sd::get_consumer_count()==0,"Unmounted after last release");
            if(result(sd::request(a),"Remount")) result(sd::release(a),"Remount cleanup");
        }
    }
    void loop(){
        static bool attempted=false, active=false;
        static int64_t next_report=0, next_sd=0;
        if(!attempted){
            attempted=true;
            if(events::subscribe<events::PowerKeyShortPressed>(power_key)==events::invalid_subscription) ESP_LOGW("SX1262_TEST","POWER-key subscription failed");
            sx1262::Config config{};
            config.frequency_hz=869618000; config.bandwidth_hz=62500; config.spreading_factor=8; config.coding_rate=8;
            auto err=sx1262::init(scheduler::wake_from_isr);
            if(err==ESP_OK) err=sx1262::configure(config);
            if(err==ESP_OK) err=sx1262::start_receive();
            if(err!=ESP_OK){ ESP_LOGE("SX1262_TEST","Startup failed: %s",esp_err_to_name(err)); const auto cleanup=sx1262::shutdown(); if(cleanup!=ESP_OK) ESP_LOGE("SX1262_TEST","Shutdown failed: %s",esp_err_to_name(cleanup)); }
            else { active=true; ESP_LOGI("SX1262_TEST","Receive only: 869.618 MHz, BW 62.5 kHz, SF8, CR 4/8"); }
            exercise_sd();
            // Keep card mounted across idle/sleep; periodic short read-only sessions.
            if(result(sd::request(a),"Persistent request")) next_sd=scheduler::now_us()+5000000;
        }
        auto now=scheduler::now_us();
        if(next_sd && now>=next_sd){
            bool ok=false;
            { sd::Session session(a); ok=session.ok(); if(ok){ struct stat s{}; check(stat(sd::mount_point,&s)==0,"Mounted root accessible"); } else ESP_LOGE(tag,"Persistent session failed: %s",esp_err_to_name(session.error())); }
            if(!ok){ result(sd::release(a),"Release after unavailable card"); next_sd=0; }
            else next_sd=scheduler::now_us()+5000000;
        }
        if(next_sd) scheduler::request_deadline(next_sd);
        if(!active) return;
        sx1262::Packet packet{}; bool available=false;
        auto err=sx1262::poll_receive(packet,available);
        if(available) ESP_LOGI("SX1262_TEST","RX packet: %u bytes, RSSI %.1f dBm, SNR %.2f dB",packet.length,packet.rssi_dbm,packet.snr_db);
        if(err!=ESP_OK) ESP_LOGW("SX1262_TEST","RX result: %s",esp_err_to_name(err));
        if(sx1262::get_state()==sx1262::State::fault){ active=false; const auto cleanup=sx1262::shutdown(); if(cleanup!=ESP_OK) ESP_LOGE("SX1262_TEST","Shutdown failed: %s",esp_err_to_name(cleanup)); return; }
        if(now>=next_report){
            sx1262::Status status{}; err=sx1262::read_status(status);
            if(err==ESP_OK) ESP_LOGI("SX1262_TEST","State: RECEIVING, raw 0x%02X, mode 0x%02X, command 0x%02X, device errors 0x%04X, BUSY %s, DIO1 %s",status.raw,status.mode,status.command_status,status.device_errors,status.busy?"HIGH":"LOW",status.dio1?"HIGH":"LOW");
            else ESP_LOGW("SX1262_TEST","Status failed: %s",esp_err_to_name(err));
            if(sx1262::get_state()==sx1262::State::fault){ active=false; const auto cleanup=sx1262::shutdown(); if(cleanup!=ESP_OK) ESP_LOGE("SX1262_TEST","Shutdown failed: %s",esp_err_to_name(cleanup)); return; }
            next_report=scheduler::now_us()+10000000;
        }
        scheduler::request_deadline(next_report);
        if(sx1262::irq_pending()) scheduler::wake();
    }
}
