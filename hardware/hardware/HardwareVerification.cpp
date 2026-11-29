// TimeService manual verification. Auto-built when present. Flash, disconnect USB,
// take outdoors, reconnect and inspect TIME_TEST report. No artificial clock writes.
// A request is made at every boot, even if a report from an earlier boot exists.
// Verification holds a separate GPS request for up to 30 minutes per boot.
// The production TimeService timeout/retry policy is unchanged.
// The previous checkpoint is printed before replacing it; a completed report is
// retained separately so a USB-triggered reset does not lose the successful result.
// Print saved reports at boot and the final current report once; no replay deadline.
#include "TimeService.h"
#include "MIA_M10Q.h"
#include "PCF85063A.h"
#include "NVS.h"
#include "Scheduler.h"
#include "esp_log.h"
#include "esp_system.h"
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cstdlib>
namespace hardware::verification {
namespace {
    namespace ts=services::time_service;
    constexpr const char *tag="TIME_TEST", *ns="time_verify";
    constexpr int64_t sec=1000000;
    constexpr int64_t hold_timeout=30*60*sec, progress_period=5*60*sec, cleanup_retry=5*sec;
    constexpr const char *verification_owner="Verification";
    char journal[3800]{};
    size_t used=0;
    bool started=false, finished=false, finishing=false, accepted=false, hold_acquired=false;
    bool first_utc_recorded=false, first_eligible_recorded=false;
    uint32_t initial_updates=0, initial_attempts=0, seen_attempts=0, seen_failures=0;
    int64_t started_at=0, hold_deadline=0, progress_at=0, cleanup_at=0;
    void record(const char *fmt,...){
        char line[320]{}; va_list ap; va_start(ap,fmt); const int n=std::vsnprintf(line,sizeof(line),fmt,ap); va_end(ap);
        if(n<0) return;
        ESP_LOGI(tag,"%s",line);
        const auto len=std::strlen(line);
        if(used+len+2>=sizeof(journal)){
            // Retain recent history and space for the final outcome.
            const char *cut=used>sizeof(journal)/2 ? std::strchr(journal+sizeof(journal)/2,'\n') : nullptr;
            if(cut){const size_t removed=static_cast<size_t>(cut+1-journal);std::memmove(journal,cut+1,used-removed+1);used-=removed;}
        }
        if(used+len+2<sizeof(journal)){std::memcpy(journal+used,line,len);used+=len;journal[used++]='\n';journal[used]=0;}
        else ESP_LOGW(tag,"Report buffer full; later lines live only");
    }
    void save(const char *key){
        nvs::Handle h{}; auto err=nvs::open(ns,nvs::Access::read_write,h);
        if(err==ESP_OK){err=nvs::write_string(h,key,journal);if(err==ESP_OK)err=nvs::commit(h);nvs::close(h);}
        if(err!=ESP_OK) ESP_LOGE(tag,"Report save %s: %s",key,esp_err_to_name(err));
    }
    void print(const char *name,const char *text){
        ESP_LOGI(tag,"===== TIME OFFLINE REPORT %s =====",name);
        while(*text){const char *end=std::strchr(text,'\n');if(!end)end=text+std::strlen(text);ESP_LOGI(tag,"%.*s",(int)(end-text),text);text=*end?end+1:end;}
        ESP_LOGI(tag,"===== END TIME OFFLINE REPORT =====");
    }
    void prior(const char *key){
        // Static scratch avoids a large allocation on the Main stack.
        static char previous[3800]; size_t len=sizeof(previous); nvs::Handle h{};
        auto err=nvs::open(ns,nvs::Access::read_only,h);
        if(err==ESP_OK){err=nvs::read_string(h,key,previous,&len);nvs::close(h);}
        if(err==ESP_OK && len>0 && len<=sizeof(previous) && previous[len-1]==0)print(key,previous);
        else if(err!=ESP_OK && !nvs::is_not_found(err))ESP_LOGW(tag,"Report read %s: %s",key,esp_err_to_name(err));
    }
    void status(const ts::Status &s){
        record("valid=%u source=%u RTC available/valid=%u/%u write_pending=%u errors=%s/%s/%s",(unsigned)s.valid,(unsigned)s.source,(unsigned)s.rtc_available,(unsigned)s.rtc_valid,(unsigned)s.rtc_write_pending,esp_err_to_name(s.last_error),esp_err_to_name(s.rtc_error),esp_err_to_name(s.gps_error));
        record("attempts=%lu failures=%lu timeout=%lu s GPS active=%u next sync=%lld us next RTC=%lld us",(unsigned long)s.attempts,(unsigned long)s.consecutive_failures,(unsigned long)s.acquisition_timeout_s,(unsigned)s.gps_sync_active,(long long)s.next_sync_us,(long long)s.next_rtc_check_us);
    }
    void gps_status(const gps::Snapshot &g){
        record("GPS state=%u owners=%u generation=%lu configured=%u PVT=%lu fix=%u sats=%u UTC available/current=%u/%u accuracy=%lu ns errors=%lu/%lu/%lu",(unsigned)g.state,(unsigned)g.active_consumers,(unsigned long)g.generation,(unsigned)g.configured,(unsigned long)g.pvt_frames,(unsigned)g.latest_fix,(unsigned)g.satellites_used,(unsigned)g.utc.available,(unsigned)g.utc.current,(unsigned long)g.utc.accuracy_ns,(unsigned long)g.checksum_errors,(unsigned long)g.oversize_frames,(unsigned long)g.uart_errors);
    }
    bool eligible(const gps::Utc &u,int64_t now){
        // Mirror the production quality gate for reporting only. Never set either clock.
        return u.available && u.current && u.received_at_us>=0 && u.received_at_us<=now && now-u.received_at_us<=gps::freshness_us && u.unix_seconds>=rtc::min_utc && u.unix_seconds<=rtc::max_utc && u.nanoseconds<1000000000U && u.accuracy_ns<=100000000U && (!u.confirmation_available || (u.confirmed_date && u.confirmed_time));
    }
    void observe_utc(const gps::Snapshot &g,int64_t now){
        if(!g.utc.available || !g.utc.current || g.utc.received_at_us<started_at || g.utc.received_at_us>now) return;
        if(!first_utc_recorded){
            first_utc_recorded=true;
            record("First observed current UTC after %lld ms: epoch=%lu accuracy=%lu ns latest fix=%u position_current=%u",(long long)((g.utc.received_at_us-started_at)/1000),(unsigned long)g.utc.unix_seconds,(unsigned long)g.utc.accuracy_ns,(unsigned)g.latest_fix,(unsigned)g.position.current);
            save("checkpoint");
        }
        if(!first_eligible_recorded && eligible(g.utc,now)){
            first_eligible_recorded=true;
            record("First observed eligible UTC after %lld ms: epoch=%lu accuracy=%lu ns latest fix=%u position_current=%u",(long long)((g.utc.received_at_us-started_at)/1000),(unsigned long)g.utc.unix_seconds,(unsigned long)g.utc.accuracy_ns,(unsigned)g.latest_fix,(unsigned)g.position.current);
            save("checkpoint");
        }
    }
    void complete_cleanup(int64_t now){
        if(gps::has_request(verification_owner)){
            if(now<cleanup_at){scheduler::request_deadline(cleanup_at);return;}
            const auto err=gps::release(verification_owner);
            record("Verification GPS release: %s",esp_err_to_name(err));
            if(gps::has_request(verification_owner)){
                cleanup_at=scheduler::now_us()+cleanup_retry;
                record("Cleanup pending; retry in 5 s");save("checkpoint");
                scheduler::request_deadline(cleanup_at);return;
            }
        }
        const auto g=gps::get_snapshot();
        record("%s: Verification ownership released",!gps::has_request(verification_owner)?"PASS":"FAIL");
        if(g.active_consumers==0){
            record("%s: receiver/UART/guard off",g.state==gps::State::off && g.power_known && !g.powered && !g.uart_active && !g.sleep_guard_active?"PASS":"FAIL");
        }else record("Other GPS consumers remain active: %u; receiver shutdown not verified",(unsigned)g.active_consumers);
        gps_status(g);
        record("FINISHED: %s",accepted?"GPS synchronization observed; periodic RTC correction and independent position tests remain open":"No GPS synchronization observed before verification ended; production policy unchanged");
        if(accepted)save("completed");
        save("checkpoint");finished=true;
        print("current",journal);
    }
}
void loop(){
    // No status polling, logging or scheduler deadline after the final report.
    if(finished) return;
    auto now=scheduler::now_us(); const auto s=ts::get_status();
    if(!started){
        started=true;started_at=now;hold_deadline=now+hold_timeout;progress_at=now+progress_period;
        initial_updates=s.external_updates;initial_attempts=seen_attempts=s.attempts;seen_failures=s.consecutive_failures;
        prior("completed");prior("checkpoint");
        record("Boot reset reason=%u; requesting GPS synchronization immediately; verification hold limit=%lld s",(unsigned)esp_reset_reason(),(long long)(hold_timeout/sec));
        status(s);
        uint32_t system=0, rtc_value=0; const auto e=ts::read_utc(system); const auto r=rtc::read_utc(rtc_value);
        record("Startup read: system=%lu (%s) RTC=%lu (%s)",(unsigned long)system,esp_err_to_name(e),(unsigned long)rtc_value,esp_err_to_name(r));
        if(e==ESP_OK && r==ESP_OK) record("%s: restored clocks within 2 seconds",std::llabs(int64_t(system)-rtc_value)<=2?"PASS":"FAIL");
        else record("NOT VERIFIED: RTC restore (clock unavailable/invalid)");
        const auto hold_err=gps::request(verification_owner);
        hold_acquired=hold_err==ESP_OK;
        record("Verification GPS hold: %s",esp_err_to_name(hold_err));
        const auto err=ts::request_sync();record("Immediate sync request: %s",esp_err_to_name(err));save("checkpoint");
        scheduler::request_deadline(hold_deadline);scheduler::request_deadline(progress_at);
        return;
    }
    if(finishing){complete_cleanup(now);return;}
    const auto g=gps::get_snapshot();
    now=scheduler::now_us();observe_utc(g,now);
    if(s.attempts!=seen_attempts){seen_attempts=s.attempts;record("GPS attempt %lu started/processed",(unsigned long)(seen_attempts-initial_attempts));status(s);save("checkpoint");}
    if(s.consecutive_failures!=seen_failures){
        seen_failures=s.consecutive_failures;status(s);
        if(seen_failures!=0){const auto delay=s.next_sync_us-now;record("%s: retry in one hour (remaining %lld s)",delay>3590*sec && delay<=3600*sec?"PASS":"CHECK",(long long)(delay/sec));
            record("TimeService attempt failed; verification retains GPS=%u, owners=%u powered=%u",(unsigned)gps::has_request(verification_owner),(unsigned)g.active_consumers,(unsigned)g.powered);}
        save("checkpoint");
    }
    if(s.external_updates!=initial_updates && s.source==ts::Source::gps && !s.gps_sync_active){
        accepted=true;
        uint32_t t=0,r=0;const auto te=ts::read_utc(t);const auto re=rtc::read_utc(r);
        record("GPS UTC accepted by TimeService (observed after %lld ms); epoch=%lu",(long long)((now-started_at)/1000),(unsigned long)s.last_external_sync_utc);
        record("Latest GPS snapshot at observation (not necessarily exact accepted frame): accuracy=%lu ns fix=%u position_current=%u",(unsigned long)g.utc.accuracy_ns,(unsigned)g.latest_fix,(unsigned)g.position.current);
        record("%s: RTC write/readback system=%lu RTC=%lu (%s)",te==ESP_OK && re==ESP_OK && !s.rtc_write_pending && std::llabs(int64_t(t)-r)<=2?"PASS":"FAIL",(unsigned long)t,(unsigned long)r,esp_err_to_name(re));
        record("%s: TimeService released GPS",!gps::has_request("TimeService")?"PASS":"FAIL");
        record("%s: next sync in 23 hours, timeout reset",s.next_sync_us-now>82790*sec && s.next_sync_us-now<=82800*sec && s.acquisition_timeout_s==60 && s.consecutive_failures==0?"PASS":"CHECK");
        status(s);finishing=true;save("checkpoint");complete_cleanup(scheduler::now_us());return;
    }
    if(now>=hold_deadline || g.state==gps::State::fault || !hold_acquired){
        record("Verification ending: %s",!hold_acquired?"GPS hold request failed":g.state==gps::State::fault?"GPS hardware fault":"30-minute safety timeout");
        status(s);gps_status(g);finishing=true;save("checkpoint");complete_cleanup(scheduler::now_us());return;
    }
    if(now>=progress_at){
        record("Verification elapsed=%lld s remaining=%lld s",(long long)((now-started_at)/sec),(long long)((hold_deadline-now)/sec));
        gps_status(g);save("checkpoint");progress_at=now+progress_period;
    }
    scheduler::request_deadline(hold_deadline);scheduler::request_deadline(progress_at);
}
}
