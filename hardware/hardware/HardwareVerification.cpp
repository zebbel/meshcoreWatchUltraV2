// Offline milestone 3.10 manual verification. Built automatically when present.
// Flash and start, unplug USB, take watch outdoors; allow up to 15 min + 5 s +
// 60 s for acquisition, shutdown and restart. Reconnect USB and open monitor.
// A completed/interrupted report is replayed every 30 s, including after reset.
// To deliberately repeat the experiment, increment report_run_id and reflash.
// Only the gps_verify/report NVS blob is written; never changes either clock.
#include "MIA_M10Q.h"
#include "NVS.h"
#include "AXP2101.h"
#include "Scheduler.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_pm.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cstddef>

namespace hardware::verification {
namespace {
    using namespace hardware::gps;
    constexpr const char *tag="GPS_TEST";
    constexpr const char *time_owner="VerificationTime", *position_owner="VerificationPosition";
    constexpr int64_t acquisition_budget=900000000;
    constexpr int64_t restart_delay=5000000;
    constexpr int64_t restart_budget=60000000;
    enum class Phase { initial, first, pause, second, finished };
    Phase phase=Phase::initial;
    int64_t deadline=0, last_report=0, start_us=0;
    uint32_t generation=0;
    bool first_stream=false, saw_utc=false, saw_position=false;
    bool time_released=false;
    bool restart_utc=false, restart_position=false;
    constexpr uint32_t report_version=1;
    constexpr uint32_t report_run_id=1; // Increment to explicitly rerun on this watch.
    constexpr int64_t replay_interval=30000000;
    constexpr int64_t checkpoint_interval=60000000;
    constexpr const char *report_namespace="gps_verify", *report_key="report";
    struct StoredReport {
        uint32_t version=report_version;
        uint32_t run_id=report_run_id;
        uint32_t complete=0;
        char text[12000]{};
    };
    StoredReport journal{};
    size_t used=0;
    bool truncated=false;
    int64_t next_replay=0, last_checkpoint=0;
    unsigned failures=0;

    void record(char level, const char *format, ...) {
        char line[384]{};
        va_list args;
        va_start(args,format);
        const int n=std::vsnprintf(line,sizeof(line),format,args);
        va_end(args);
        if (n<0) return;
        if (level=='E') ESP_LOGE(tag,"%s",line);
        else if (level=='W') ESP_LOGW(tag,"%s",line);
        else ESP_LOGI(tag,"%s",line);
        const size_t len=std::strlen(line);
        if (used+len+4>=sizeof(journal.text)) { truncated=true; return; }
        journal.text[used++]=level;
        journal.text[used++]=' ';
        std::memcpy(journal.text+used,line,len);
        used+=len;
        journal.text[used++]='\n';
        journal.text[used]=0;
        if (static_cast<size_t>(n)>=sizeof(line)) truncated=true;
    }
    bool checkpoint(bool complete=false) {
        journal.complete=complete ? 1U : 0U;
        nvs::Handle handle{};
        auto err=nvs::open(report_namespace,nvs::Access::read_write,handle);
        if (err==ESP_OK) {
            err=nvs::write_blob(handle,report_key,&journal,offsetof(StoredReport,text)+used+1);
            if (err==ESP_OK) err=nvs::commit(handle);
            nvs::close(handle);
        }
        last_checkpoint=scheduler::now_us();
        if (err!=ESP_OK) ESP_LOGE(tag,"Offline report save failed: %s; RAM report retained",esp_err_to_name(err));
        else ESP_LOGI(tag,"Offline report saved (%u bytes, complete=%u)",(unsigned)used,(unsigned)journal.complete);
        return err==ESP_OK;
    }
    bool restore_report() {
        nvs::Handle handle{};
        auto err=nvs::open(report_namespace,nvs::Access::read_only,handle);
        size_t length=sizeof(journal);
        if (err==ESP_OK) {
            err=nvs::read_blob(handle,report_key,&journal,&length);
            nvs::close(handle);
        }
        constexpr size_t header=offsetof(StoredReport,text);
        if (err==ESP_OK && length>header && length<=header+sizeof(journal.text) &&
            journal.version==report_version && journal.run_id==report_run_id &&
            journal.complete<=1 && journal.text[length-header-1]==0 &&
            std::strlen(journal.text)==length-header-1) {
            used=length-header-1;
            return true;
        }
        if (err!=ESP_OK && !nvs::is_not_found(err))
            ESP_LOGW(tag,"Offline report read failed: %s",esp_err_to_name(err));
        journal.version=report_version;
        journal.run_id=report_run_id;
        journal.complete=0;
        std::memset(journal.text,0,sizeof(journal.text));
        used=0;
        return false;
    }
    void replay() {
        ESP_LOGI(tag,"===== GPS OFFLINE REPORT run=%u %s =====",(unsigned)report_run_id,
                 journal.complete ? "FINISHED" : "INTERRUPTED (last checkpoint)");
        // Print line by line: avoid exceeding the serial logging buffer.
        const char *line=journal.text;
        while (*line) {
            const char *end=std::strchr(line,'\n');
            if (!end) end=line+std::strlen(line);
            ESP_LOGI(tag,"%.*s",(int)(end-line),line);
            line=*end ? end+1 : end;
        }
        ESP_LOGI(tag,"===== END GPS OFFLINE REPORT =====");
        next_replay=scheduler::now_us()+replay_interval;
        scheduler::request_deadline(next_replay);
    }
    void complete_report() {
        record('I',"Verification ended; failed checks=%u; acquisition warnings are not passes",failures);
        if (truncated) ESP_LOGW(tag,"Offline transcript truncated; see preceding saved checks");
        const bool persisted=checkpoint(true);
        if (!persisted) record('W',"Final NVS save failed: this report is RAM-only until reset");
        phase=Phase::finished;
        replay();
    }


    bool check(bool ok, const char *label) {
        if (ok) record('I',"PASS: %s",label);
        else { ++failures; record('E',"FAIL: %s",label); }
        return ok;
    }
    bool result(esp_err_t err, const char *label) {
        if (err!=ESP_OK) record('E',"%s: %s",label,esp_err_to_name(err));
        return check(err==ESP_OK,label);
    }
    void heap(const char *label) {
        constexpr uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
        record('I',"%s internal heap=%u largest=%u",label,
                 (unsigned)heap_caps_get_free_size(caps),(unsigned)heap_caps_get_largest_free_block(caps));
    }
    void report(const Snapshot &s) {
        record('I',"state=%u generation=%lu consumers=%u cfg=%u pvt=%lu fix=%u sats=%u power=%u known=%u uart=%u guard=%u errors=%lu/%lu/%lu attempts=%lu",
                 (unsigned)s.state,(unsigned long)s.generation,(unsigned)s.active_consumers,(unsigned)s.configured,
                 (unsigned long)s.pvt_frames,(unsigned)s.latest_fix,(unsigned)s.satellites_used,
                 (unsigned)s.powered,(unsigned)s.power_known,(unsigned)s.uart_active,(unsigned)s.sleep_guard_active,
                 (unsigned long)s.checksum_errors,(unsigned long)s.oversize_frames,(unsigned long)s.uart_errors,
                 (unsigned long)s.configuration_attempts);
        if (s.utc.current) {
            record('I',"UTC epoch=%lu +%lu ns tAcc=%lu ns confirmed=%u/%u/%u received=%lld us",
                     (unsigned long)s.utc.unix_seconds,(unsigned long)s.utc.nanoseconds,(unsigned long)s.utc.accuracy_ns,
                     (unsigned)s.utc.confirmation_available,(unsigned)s.utc.confirmed_date,(unsigned)s.utc.confirmed_time,
                     (long long)s.utc.received_at_us);
        }
        if (s.position.current) {
            record('I',"Position latE7=%ld lonE7=%ld hMSL=%ld mm altitudeValid=%u hAcc=%lu mm vAcc=%lu mm speed=%ld mm/s courseE5=%ld",
                     (long)s.position.latitude_e7,(long)s.position.longitude_e7,(long)s.position.altitude_msl_mm,
                     (unsigned)s.position.altitude_valid,(unsigned long)s.position.horizontal_accuracy_mm,
                     (unsigned long)s.position.vertical_accuracy_mm,(long)s.position.ground_speed_mm_s,(long)s.position.heading_e5);
        }
    }
    bool verify_rail(bool expected) {
        bool powered=false;
        const auto err=axp2101::get_power(axp2101::Rail::gps,powered);
        if (err!=ESP_OK) record('E',"GPS rail read failed: %s",esp_err_to_name(err));
        return check(err==ESP_OK && powered==expected,expected ? "PMU GPS rail on" : "PMU GPS rail off");
    }
    bool release_if_owned(const char *owner) {
        return !has_request(owner) || result(release(owner),owner);
    }
    void finish_failure(const Snapshot &s) {
        report(s);
        ++failures;
        record('E',"Receiver/cleanup failure: %s / %s",esp_err_to_name(s.last_error),esp_err_to_name(s.cleanup_error));
        release_if_owned(time_owner); release_if_owned(position_owner);
        heap("After fault cleanup attempt");
        complete_report();
    }
    void finish_cycle(bool first, const Snapshot &before, int64_t now) {
        report(before);
        if (first && !time_released) {
            if (!result(release(time_owner),"Release time consumer at test deadline")) {
                finish_failure(get_snapshot()); return;
            }
            time_released=true;
            const auto s=get_snapshot();
            check(s.active_consumers==1 && s.generation==generation && s.powered && s.uart_active,
                  "Position consumer survives time release");
            checkpoint();
        }
        if (!result(release(position_owner),"Last release")) {
            finish_failure(get_snapshot()); return;
        }
        const auto s=get_snapshot();
        check(s.state==State::off && s.active_consumers==0 && !s.powered && s.power_known &&
              !s.uart_active && !s.sleep_guard_active,"GPS off, UART and PM guard released");
        verify_rail(false);
        check(!s.position.current && !s.utc.current,"No stale current fix/time after stop");
        check((!before.position.available || s.position.available) &&
              (!before.utc.available || s.utc.available),"Previously valid data retained in RAM");
        heap("After stop");
        esp_pm_dump_locks(stdout);
        if (first) {
            phase=Phase::pause;
            deadline=scheduler::now_us()+restart_delay;
            checkpoint();
            scheduler::request_deadline(deadline);
        } else {
            record('I',"Verification complete; GPS remains off. Hardware results above.");
            complete_report();
        }
    }
}

void loop() {
    const int64_t now=scheduler::now_us();
    if (phase==Phase::finished) {
        if (now>=next_replay) replay();
        else scheduler::request_deadline(next_replay);
        return;
    }
    if (phase==Phase::initial) {
        if (restore_report()) {
            phase=Phase::finished;
            replay();
            return;
        }
        record('I',"Offline acquisition test: 900 s first attempt, 60 s restart; unplug USB and go outdoors");
        checkpoint();
        heap("Before GPS request");
        const auto s=get_snapshot();
        if (!check(s.state==State::off && s.active_consumers==0 && !s.uart_active && !s.sleep_guard_active,
                   "Default off") || !verify_rail(false)) { complete_report(); return; }
        check(request(nullptr)==ESP_ERR_INVALID_ARG,"Null consumer rejected");
        check(request("")==ESP_ERR_INVALID_ARG,"Empty consumer rejected");
        check(release(time_owner)==ESP_ERR_INVALID_STATE,"Unmatched release rejected");
        if (!result(request(time_owner),"First request")) { complete_report(); return; }
        check(request(time_owner)==ESP_ERR_INVALID_STATE,"Duplicate request rejected");
        if (!result(request(position_owner),"Second request")) { finish_failure(get_snapshot()); return; }
        const auto active=get_snapshot();
        generation=active.generation;
        check(active.active_consumers==2,"Two consumers share GPS");
        start_us=now;
        checkpoint();
        deadline=now+acquisition_budget;
        last_report=0;
        phase=Phase::first;
    }
    if (phase==Phase::pause) {
        if (now<deadline) { scheduler::request_deadline(deadline); return; }
        heap("Before restart (after idle)");
        start_us=now;
        if (!result(request(position_owner),"Restart request")) { complete_report(); return; }
        const auto s=get_snapshot();
        check(s.generation!=generation && s.active_consumers==1,"New session generation");
        generation=s.generation;
        check((!s.position.current || s.position.received_at_us>=start_us) &&
              (!s.utc.current || s.utc.received_at_us>=start_us),"Old samples not current after restart");
        deadline=now+restart_budget;
        last_report=0;
        phase=Phase::second;
    }
    const auto s=get_snapshot();
    if (s.state==State::fault) { finish_failure(s); return; }
    if (s.pvt_frames && (!last_report || now-last_report>=60000000)) {
        last_report=now; report(s);
    }
    if (phase==Phase::first) {
        if (!first_stream && s.configured && s.pvt_frames) {
            first_stream=true;
            check(s.uart_active && s.sleep_guard_active && s.powered,"UBX configured and stream active");
            verify_rail(true);
            heap("GPS active");
            esp_pm_dump_locks(stdout);
            checkpoint();
        }
        if (s.utc.current && !saw_utc) {
            saw_utc=true;
            record('I',"First valid UTC after %lld ms",(long long)((s.utc.received_at_us-start_us)/1000));
            check(s.utc.received_at_us>=start_us,"Fresh independent UTC sample");
            report(s);
            if (!result(release(time_owner),"Release time consumer after UTC")) { finish_failure(get_snapshot()); return; }
            time_released=true;
            const auto active=get_snapshot();
            check(active.active_consumers==1 && active.generation==generation && active.powered && active.uart_active,
                  "Position consumer survives time release");
            checkpoint();
        }
        if (s.position.current && !saw_position) {
            saw_position=true;
            record('I',"First valid position after %lld ms",(long long)((s.position.received_at_us-start_us)/1000));
            check(s.position.received_at_us>=start_us,"Fresh position sample");
            report(s);
            checkpoint();
        }
        if ((saw_position && saw_utc && s.pvt_frames>=3) || now>=deadline) {
            if (!first_stream) record('W',"NOT VERIFIED: UBX NAV-PVT stream");
            if (!saw_utc) record('W',"NOT VERIFIED: valid UTC within test window");
            if (!saw_position) record('W',"NOT VERIFIED: valid position within test window");
            finish_cycle(true,s,now); return;
        }
    } else if (phase==Phase::second) {
        if (s.utc.current && !restart_utc) {
            restart_utc=true;
            record('I',"Restart valid UTC after %lld ms",(long long)((s.utc.received_at_us-start_us)/1000));
            report(s);
            checkpoint();
        }
        if (s.position.current && !restart_position) {
            restart_position=true;
            record('I',"Restart valid position after %lld ms",(long long)((s.position.received_at_us-start_us)/1000));
            report(s);
            checkpoint();
        }
        if ((s.configured && s.pvt_frames>=3 && s.utc.current && s.position.current) || now>=deadline) {
            check(s.configured && s.pvt_frames>=3,"UBX stream restored after restart");
            if (!s.utc.current) record('W',"NOT VERIFIED: warm restart UTC acquisition");
            if (!s.position.current) record('W',"NOT VERIFIED: warm restart position acquisition");
            report(s);
            finish_cycle(false,s,now); return;
        }
    }
    if (now-last_checkpoint>=checkpoint_interval) checkpoint();
    // Main waits for a new worker snapshot or the test deadline, never periodic polling.
    scheduler::request_deadline(deadline);
}
}
