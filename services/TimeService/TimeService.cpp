#include "TimeService.h"
#include "PCF85063A.h"
#include "MIA_M10Q.h"
#include "Scheduler.h"
#include "Startup.h"
#include "freertos/FreeRTOS.h"
#include "esp_log.h"
#include <sys/time.h>
#include <algorithm>
#include <cstdlib>

namespace services::time_service {
namespace {
    namespace rtc=hardware::rtc;
    namespace gps=hardware::gps;
    constexpr const char *tag="TimeService", *owner="TimeService";
    constexpr int64_t second=1000000, rtc_period=900*second, sync_period=23*3600*second, retry_period=3600*second;
    constexpr int64_t cleanup_retry=5*second;
    Status state{}, published{};
    portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
    bool ready=false, sync_command=false, phone_pending=false;
    bool power_suspended=false; // Main writes; mailbox readers use lock
    uint32_t phone_value=0;
    bool owned=false, release_pending=false;
    int64_t release_due=0, last_gps_sample=-1;
    uint32_t opportunistic_generation=0;
    bool opportunistic_used=false;
    bool in_range(uint32_t t){return t>=rtc::min_utc && t<=rtc::max_utc;}
    void publish(){
        portENTER_CRITICAL(&lock);
        const bool changed=published.attempts!=state.attempts || published.consecutive_failures!=state.consecutive_failures || published.external_updates!=state.external_updates || published.gps_sync_active!=state.gps_sync_active || published.last_sync_utc!=state.last_sync_utc;
        published=state; portEXIT_CRITICAL(&lock);
        if(changed) scheduler::wake();
    }
    int64_t wall_us(){timeval t{}; return gettimeofday(&t,nullptr)==0 ? int64_t(t.tv_sec)*second+t.tv_usec : -1;}
    bool set_clock(int64_t target, Source source){
        if(target<0 || target/second<rtc::min_utc || target/second>rtc::max_utc){state.last_error=ESP_ERR_INVALID_ARG; return false;}
        const auto old=wall_us();
        timeval t{}; t.tv_sec=target/second; t.tv_usec=target%second;
        if(settimeofday(&t,nullptr)!=0){state.last_error=ESP_FAIL; return false;}
        state.last_correction_us=state.valid && old>=0 ? target-old : 0;
        state.valid=true; state.source=source; state.last_sync_utc=static_cast<uint32_t>(t.tv_sec); state.last_error=ESP_OK;
        return true;
    }
    bool valid_wall_time(int64_t t){return t>=0 && t/second>=rtc::min_utc && t/second<=rtc::max_utc;}
    void write_rtc(int64_t t){
        state.rtc_error=valid_wall_time(t)?rtc::write_utc(static_cast<uint32_t>(t/second)):ESP_FAIL;
        state.rtc_write_pending=state.rtc_error!=ESP_OK;
        state.rtc_valid=!state.rtc_write_pending;
    }
    void rtc_check(){
        if(!rtc::is_available()) state.rtc_error=rtc::init();
        state.rtc_available=rtc::is_available();
        uint32_t value=0;
        if(state.rtc_available) state.rtc_error=rtc::read_utc(value);
        state.rtc_valid=state.rtc_available && state.rtc_error==ESP_OK && in_range(value);
        // Never let an old RTC overwrite a newer accepted external time after a failed write.
        if(state.rtc_write_pending && state.valid && state.rtc_available){
            const auto t=wall_us();
            if(valid_wall_time(t)) write_rtc(t);
        } else if(state.rtc_valid){
            const auto t=wall_us();
            if(!state.valid || t<0 || std::llabs(int64_t(value)*second-t)>2*second){
                set_clock(int64_t(value)*second,Source::rtc);
            }
        }
        state.next_rtc_check_us=scheduler::now_us()+rtc_period;
    }
    void stop_gps(){
        if(!owned){release_pending=false;state.gps_sync_active=false;return;}
        const auto err=gps::release(owner);
        state.gps_error=err;
        owned=gps::has_request(owner);
        release_pending=owned;
        state.gps_sync_active=owned;
        if(owned) release_due=scheduler::now_us()+cleanup_retry;
        else state.acquisition_deadline_us=0;
    }
    bool external(int64_t target, Source source){
        if(!set_clock(target,source)) return false;
        state.last_external_sync_utc=state.last_sync_utc;
        ++state.external_updates;
        state.consecutive_failures=0; state.acquisition_timeout_s=60;
        state.rtc_write_pending=true;
        if(!rtc::is_available()) state.rtc_error=rtc::init();
        state.rtc_available=rtc::is_available();
        if(state.rtc_available){
            write_rtc(wall_us());
        } else state.rtc_valid=false;
        stop_gps();
        state.next_sync_us=scheduler::now_us()+sync_period;
        ESP_LOGD(tag,"External UTC accepted, source=%u RTC=%s",(unsigned)source,esp_err_to_name(state.rtc_error));
        return true;
    }
    void failed(esp_err_t err){
        state.last_error=err;
        if(state.consecutive_failures<UINT32_MAX) ++state.consecutive_failures;
        state.acquisition_timeout_s=std::min<uint32_t>(state.acquisition_timeout_s*2U,state.valid?300U:900U);
        stop_gps();
        state.next_sync_us=scheduler::now_us()+retry_period;
    }
    bool use_gps(const gps::Snapshot &s,int64_t now){
        const auto &u=s.utc;
        // Accept UTC only from the configured, running receiver generation.
        // Time-only fixes remain valid; no position dependency or fixed-node fence.
        if(s.state!=gps::State::running || !s.configured || !u.available || !u.current || u.received_at_us<0 || u.received_at_us>now || now-u.received_at_us>=gps::freshness_us || u.received_at_us<=last_gps_sample || !in_range(u.unix_seconds) || u.nanoseconds>=1000000000U || u.accuracy_ns>100000000U || (u.confirmation_available && (!u.confirmed_date || !u.confirmed_time))) return false;
        if(!external(int64_t(u.unix_seconds)*second+u.nanoseconds/1000+now-u.received_at_us,Source::gps)) return false;
        last_gps_sample=u.received_at_us; opportunistic_used=true;
        return true;
    }
}
void init(){
    rtc_check();
    state.next_sync_us=scheduler::now_us()+(state.valid?sync_period:0);
    portENTER_CRITICAL(&lock); published=state; ready=true; portEXIT_CRITICAL(&lock);
    ESP_LOGI(tag,"Initialized UTC valid=%u RTC=%s",(unsigned)state.valid,esp_err_to_name(state.rtc_error));
}
Status get_status(){portENTER_CRITICAL(&lock); auto s=published; portEXIT_CRITICAL(&lock); return s;}
bool is_valid(){return get_status().valid;}
esp_err_t read_utc(uint32_t &seconds){
    if(!is_valid()) return ESP_ERR_INVALID_STATE;
    const auto t=wall_us(); if(!valid_wall_time(t)) return ESP_ERR_INVALID_STATE;
    seconds=static_cast<uint32_t>(t/second); return ESP_OK;
}
uint32_t now_utc(){uint32_t t=0; read_utc(t); return t;}
esp_err_t request_sync(){
    portENTER_CRITICAL(&lock); const bool ok=ready&&!power_suspended; if(ok) sync_command=true; portEXIT_CRITICAL(&lock);
    if(!ok) return ESP_ERR_INVALID_STATE;
    scheduler::wake(); return ESP_OK;
}
esp_err_t synchronize_from_phone(uint32_t value){
    if(!in_range(value)) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&lock); const bool ok=ready&&!power_suspended; if(ok){phone_value=value;phone_pending=true;} portEXIT_CRITICAL(&lock);
    if(!ok) return ESP_ERR_INVALID_STATE;
    scheduler::wake(); return ESP_OK;
}
void set_power_suspended(bool value){
    if(power_suspended==value)return;
    portENTER_CRITICAL(&lock);power_suspended=value;portEXIT_CRITICAL(&lock);
    scheduler::wake();
}
void loop(){
    if(!startup::is_ready()) return;
    if(power_suspended){
        // Apply an already admitted phone time value before releasing GPS;
        // keep a pending synchronization request for recovery, not a new fix.
        portENTER_CRITICAL(&lock);const bool phone=phone_pending;const auto value=phone_value;phone_pending=false;portEXIT_CRITICAL(&lock);
        if(phone)external(int64_t(value)*second,Source::smartphone);
        if(owned&&(!release_pending||scheduler::now_us()>=release_due))stop_gps();
        if(owned)scheduler::request_deadline(release_due);
        publish();return;
    }
    bool force, phone; uint32_t value;
    portENTER_CRITICAL(&lock); force=sync_command; sync_command=false; phone=phone_pending; phone_pending=false; value=phone_value; portEXIT_CRITICAL(&lock);
    auto now=scheduler::now_us();
    if(now>=state.next_rtc_check_us) rtc_check();
    const bool phone_applied=phone && external(int64_t(value)*second,Source::smartphone);
    if(phone_applied) force=false;
    now=scheduler::now_us();
    if(release_pending && now>=release_due) stop_gps();
    auto s=gps::get_snapshot();
    if(s.generation!=opportunistic_generation){opportunistic_generation=s.generation;opportunistic_used=false;}
    if(phone_applied && s.state!=gps::State::off) opportunistic_used=true;
    // Once per receiver generation for unsolicited observations; requested synchronization can use any fresh sample.
    if(!release_pending && !phone && (owned || force || now>=state.next_sync_us || !opportunistic_used)){
        if(use_gps(s,now)) force=false;
        else if(s.state==gps::State::starting || s.state==gps::State::acquiring || s.state==gps::State::running)
            gps::request_utc_sample(); // Coalesced; does not add ownership or wake another task.
    }
    now=scheduler::now_us();
    if(owned && !release_pending){
        if(s.state==gps::State::fault){failed(s.last_error==ESP_OK?ESP_FAIL:s.last_error);force=false;}
        else if(now>=state.acquisition_deadline_us){failed(ESP_ERR_TIMEOUT);force=false;}
    }
    if(!owned && !release_pending && (force || now>=state.next_sync_us)){
        state.acquisition_timeout_s=std::min<uint32_t>(state.acquisition_timeout_s,state.valid?300U:900U);
        ++state.attempts;
        const auto err=gps::request(owner); state.gps_error=err;
        if(err==ESP_OK){owned=true;state.gps_sync_active=true;state.acquisition_deadline_us=scheduler::now_us()+int64_t(state.acquisition_timeout_s)*second;}
        else failed(err);
    }
    scheduler::request_deadline(state.next_rtc_check_us);
    if(release_pending) scheduler::request_deadline(release_due);
    else if(owned) scheduler::request_deadline(state.acquisition_deadline_us);
    else scheduler::request_deadline(state.next_sync_us);
    publish();
}
}
