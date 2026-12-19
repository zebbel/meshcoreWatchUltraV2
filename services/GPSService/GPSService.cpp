#include "GPSService.h"
#include "MIA_M10Q.h"
#include "Scheduler.h"
#include "Startup.h"
#include "EventBus.h"
#include "freertos/FreeRTOS.h"
#include "esp_log.h"

namespace services::gps_service {
namespace {
    namespace gps=hardware::gps;
    constexpr const char *tag="GPSService", *owner="GPSService";
    constexpr int64_t second=1000000;
    Status state{}, published{};
    portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
    bool initialized=false, config_pending=false, position_pending=false;
    bool power_suspended=false; // Main writes; mailbox readers use lock
    bool continuous_pending=false, continuous_value=false;
    bool view_pending=false, view_value=false;
    bool demand_active=false; // Main-owned stream demand from this service.
    int64_t demand_request_started_us=-1;
    Config pending{};
    bool restart_after_release=false, attempt_has_fix=false;

    Mode mode_for(const Config &c){
        return !c.enabled?Mode::disabled:c.on_demand?Mode::on_demand:c.interval_seconds?Mode::periodic:Mode::continuous;
    }
    Mode effective_mode(){
        if(state.continuous_requested || state.mode==Mode::continuous)return Mode::continuous;
        if(state.mode==Mode::on_demand)return Mode::on_demand;
        return state.position_requested?Mode::periodic:state.mode;
    }
    bool equal(const Config &a,const Config &b){
        return a.enabled==b.enabled && a.interval_seconds==b.interval_seconds && a.timeout_seconds==b.timeout_seconds && a.on_demand==b.on_demand;
    }
    int64_t next_delay(){
        return int64_t((state.effective_mode==Mode::continuous||state.effective_mode==Mode::on_demand)?continuous_fault_retry_seconds:state.config.interval_seconds)*second;
    }
    void increment(uint32_t &value){if(value<UINT32_MAX)++value;}
    bool fresh(const gps::Snapshot &s,int64_t now){
        const auto &p=s.position;
        // The UBX decoder already validates the fix and coordinates. Recheck
        // the cached driver snapshot at this trust boundary; invalid samples
        // cannot replace an eligible observation or complete an acquisition.
        const bool position_fix=p.fix==gps::FixType::fix_2d||p.fix==gps::FixType::fix_3d||p.fix==gps::FixType::combined;
        return s.state==gps::State::running && s.configured && p.available && p.current && position_fix &&
               p.latitude_e7>=-900000000 && p.latitude_e7<=900000000 &&
               p.longitude_e7>=-1800000000 && p.longitude_e7<=1800000000 &&
               p.received_at_us>=0 && p.received_at_us<=now && now-p.received_at_us<gps::freshness_us;
    }
    bool usable(PositionState s){return s==PositionState::live || s==PositionState::cached;}
    int64_t cache_limit(const Status &s){
        // Two configured intervals; continuous acquisition requires a live fix.
        if(s.effective_mode==Mode::continuous)return 0;
        if(s.effective_mode==Mode::on_demand)return gps::freshness_us;
        const auto interval=s.config.interval_seconds?s.config.interval_seconds:default_interval_seconds;
        return 2*int64_t(interval)*second;
    }
    void age_position(Status &s,int64_t now,bool live){
        auto &p=s.position;
        if(p.received_at_us<0){p.state=PositionState::unavailable;p.age_us=-1;return;}
        if(p.received_at_us>now){p.age_us=-1;p.state=PositionState::stale;return;}
        p.age_us=now-p.received_at_us;
        if(live && p.age_us<gps::freshness_us)p.state=PositionState::live;
        else p.state=p.age_us<cache_limit(s)?PositionState::cached:PositionState::stale;
    }
    void clear_satellites(Status &s){
        s.satellite_data_valid=false;
        s.satellites_visible=s.satellites_received=s.satellites_tracked=0;
        s.satellites_used_nav_sat=s.satellite_count=0;
        s.satellite_epoch_ms=0;s.satellite_received_at_us=-1;
        for(auto &entry:s.satellites)entry=Satellite{};
    }
    void age_satellites(Status &s,int64_t now){
        if(!s.satellite_data_valid || s.satellite_received_at_us<0 ||
           s.satellite_received_at_us>now || now-s.satellite_received_at_us>=gps::freshness_us)
            clear_satellites(s);
    }
    void observe_satellites(const gps::Snapshot &sample){
        const auto &sat=sample.satellites;
        if(!sat.valid){clear_satellites(state);return;}
        static_assert(max_satellites==gps::max_satellites);
        state.satellite_data_valid=true;
        state.satellites_visible=sat.visible;state.satellites_received=sat.received;
        state.satellites_tracked=sat.tracked;state.satellites_used_nav_sat=sat.used;
        state.satellite_count=sat.count;state.satellite_epoch_ms=sat.epoch_ms;
        state.satellite_received_at_us=sat.received_at_us;
        for(size_t i=0;i<max_satellites;++i){
            const auto &v=sat.entries[i];
            state.satellites[i]={v.gnss_id,v.sv_id,v.cn0_dbhz,v.quality,v.used};
        }
    }
    void finish_elapsed(int64_t now){
        if(state.acquisition_started_us>=0 && state.acquisition_finished_us<0)
            state.acquisition_finished_us=now<state.acquisition_started_us?state.acquisition_started_us:now;
    }
    void observe(const gps::Snapshot &s,int64_t now){
        observe_satellites(s);
        age_satellites(state,now);
        state.receiver_state=static_cast<ReceiverState>(s.state);
        state.powered=s.powered;state.power_known=s.power_known;state.receiver_configured=s.configured;
        state.wake_lead_ms=s.wake_lead_ms;state.receiver_streaming=s.streaming;
        state.satellites_used=s.satellites_used;state.latest_fix=static_cast<FixType>(s.latest_fix);
        state.receiver_generation=s.generation;
        state.active_consumers=static_cast<uint8_t>(s.active_consumers);
        state.receiver_error=s.last_error;state.receiver_cleanup_error=s.cleanup_error;
        bool live_observed=fresh(s,now);
        const auto &p=s.position;
        // Accept a fresh observation once, including an independently activated
        // TimeService session. Never re-timestamp a cached driver sample.
        if(live_observed && p.received_at_us>state.position.received_at_us){
            auto &o=state.position;
            o.fix=static_cast<FixType>(p.fix);o.altitude_valid=p.altitude_valid;o.satellites=p.satellites;
            o.latitude_e7=p.latitude_e7;o.longitude_e7=p.longitude_e7;
            o.altitude_msl_mm=p.altitude_msl_mm;o.ground_speed_mm_s=p.ground_speed_mm_s;o.heading_e5=p.heading_e5;
            o.horizontal_accuracy_mm=p.horizontal_accuracy_mm;o.vertical_accuracy_mm=p.vertical_accuracy_mm;
            o.speed_accuracy_mm_s=p.speed_accuracy_mm_s;o.heading_accuracy_e5=p.heading_accuracy_e5;
            o.received_at_us=p.received_at_us;++o.revision;
        }
        // A live flag must describe the cached observation itself.
        live_observed=live_observed && p.received_at_us==state.position.received_at_us;
        age_position(state,now,live_observed);
        // On-demand's elapsed timer belongs to GPSService's powered session,
        // not to a particular UART window. A fresh fix from TimeService also
        // counts; the retained cache alone must never finish the new timer.
        if(live_observed && state.owns_receiver && state.effective_mode==Mode::on_demand &&
           state.phase!=Phase::releasing){
            state.last_fix_us=p.received_at_us;
            finish_elapsed(p.received_at_us);
        }
    }
    void age_elapsed(Status &s,int64_t now){
        if(s.acquisition_started_us<0){s.acquisition_elapsed_seconds=0;return;}
        const auto end=s.acquisition_finished_us>=0?s.acquisition_finished_us:now;
        const auto elapsed=end>s.acquisition_started_us?(end-s.acquisition_started_us)/second:0;
        s.acquisition_elapsed_seconds=elapsed>UINT32_MAX?UINT32_MAX:static_cast<uint32_t>(elapsed);
    }
    bool status_changed(const Status &a,const Status &b){
        return a.config_revision!=b.config_revision || a.phase!=b.phase || a.effective_mode!=b.effective_mode ||
            a.continuous_requested!=b.continuous_requested || a.position_requested!=b.position_requested ||
            a.owns_receiver!=b.owns_receiver || a.attempts!=b.attempts || a.acquisitions_with_fix!=b.acquisitions_with_fix ||
            a.acquisition_failures!=b.acquisition_failures || a.timeouts!=b.timeouts || a.receiver_faults!=b.receiver_faults ||
            a.receiver_state!=b.receiver_state || a.powered!=b.powered || a.power_known!=b.power_known ||
            a.receiver_configured!=b.receiver_configured || a.wake_lead_ms!=b.wake_lead_ms ||
            a.receiver_streaming!=b.receiver_streaming || a.live_view_requested!=b.live_view_requested ||
            a.active_consumers!=b.active_consumers ||
            a.receiver_generation!=b.receiver_generation || a.latest_fix!=b.latest_fix ||
            a.receiver_error!=b.receiver_error || a.receiver_cleanup_error!=b.receiver_cleanup_error ||
            a.last_error!=b.last_error || a.release_error!=b.release_error || a.position.state!=b.position.state ||
            a.satellite_data_valid!=b.satellite_data_valid || a.satellite_received_at_us!=b.satellite_received_at_us ||
            a.acquisition_started_us!=b.acquisition_started_us || a.acquisition_finished_us!=b.acquisition_finished_us;
    }
    void publish(){
        // Main is the sole writer; readers only copy under the same lock.
        portENTER_CRITICAL(&lock);
        const bool changed=status_changed(state,published);
        const bool had_fix=usable(published.position.state), has_fix=usable(state.position.state);
        if(changed)++state.status_revision;
        const auto status_drops=state.status_event_drops, fix_drops=state.fix_event_drops;
        published=state;portEXIT_CRITICAL(&lock);
        if(changed && !events::publish(events::GpsStatusChanged{state.status_revision}))increment(state.status_event_drops);
        if(had_fix!=has_fix){
            const bool sent=has_fix?events::publish(events::GpsFixAcquired{}):events::publish(events::GpsFixLost{});
            if(!sent)increment(state.fix_event_drops);
        }
        if(state.status_event_drops!=status_drops||state.fix_event_drops!=fix_drops){
            portENTER_CRITICAL(&lock);published=state;portEXIT_CRITICAL(&lock);
        }
    }
    void schedule(){
        // Observe after release as well as before it: the last owner may have
        // stopped the physical receiver, while another owner may keep it live.
        const auto sample=gps::get_snapshot();
        observe(sample,scheduler::now_us());
        if(state.next_acquisition_us>=0)scheduler::request_deadline(state.next_acquisition_us);
        if(state.acquisition_deadline_us>=0)scheduler::request_deadline(state.acquisition_deadline_us);
        if(state.next_release_retry_us>=0)scheduler::request_deadline(state.next_release_retry_us);
        if(state.position.state==PositionState::live)scheduler::request_deadline(state.position.received_at_us+gps::freshness_us);
        else if(state.position.state==PositionState::cached)scheduler::request_deadline(state.position.received_at_us+cache_limit(state));
        if(state.satellite_data_valid)scheduler::request_deadline(state.satellite_received_at_us+gps::freshness_us);
        publish();
    }
    void idle(int64_t now,bool immediate){
        finish_elapsed(now);
        state.phase=state.effective_mode==Mode::disabled?Phase::disabled:Phase::waiting;
        state.next_acquisition_us=state.effective_mode==Mode::disabled?-1:now+(immediate?0:next_delay());
        state.acquisition_deadline_us=-1;
        state.next_release_retry_us=-1;
        attempt_has_fix=false;demand_active=false;demand_request_started_us=-1;
    }
    void begin_release(bool restart,int64_t now){
        finish_elapsed(now);
        restart_after_release=restart;
        state.phase=Phase::releasing;
        state.next_acquisition_us=-1;
        state.acquisition_deadline_us=-1;
        state.next_release_retry_us=now;
    }
    void release_owned(){
        const auto err=gps::release(owner);
        state.release_error=err;
        state.owns_receiver=err!=ESP_OK && gps::has_request(owner);
        const auto now=scheduler::now_us();
        if(state.owns_receiver){
            state.next_release_retry_us=now+int64_t(cleanup_retry_seconds)*second;
            ESP_LOGW(tag,"Release pending: %s",esp_err_to_name(err));
        }else{
            idle(now,restart_after_release);
            if(err!=ESP_OK)ESP_LOGW(tag,"Release reported error: %s",esp_err_to_name(err));
        }
    }
    void finish_one_shot(){state.position_requested=false;state.effective_mode=effective_mode();}
    void apply(const Config &config,bool changed,bool continuous,bool requested,bool force,int64_t now){
        const auto old=state.effective_mode;
        const bool config_changed=changed && !equal(config,state.config);
        const bool mode_config_changed=config_changed &&
            (config.enabled!=state.config.enabled || config.interval_seconds!=state.config.interval_seconds || config.on_demand!=state.config.on_demand);
        if(config_changed){
            state.config=config;state.mode=mode_for(config);++state.config_revision;state.last_error=ESP_OK;
            ESP_LOGI(tag,"Configuration applied: enabled=%u interval=%lu s timeout=%lu s on_demand=%u",unsigned(config.enabled),
                static_cast<unsigned long>(config.interval_seconds),static_cast<unsigned long>(config.timeout_seconds),unsigned(config.on_demand));
        }
        if(continuous)state.continuous_requested=requested;
        // Continuous acquisition already seeks a fix; no separate deadline or
        // second consumer is created for a one-shot in that mode.
        if(force)state.position_requested=true;
        state.effective_mode=effective_mode();
        if(state.effective_mode==Mode::continuous)state.position_requested=false;
        const bool restart=old!=state.effective_mode || (mode_config_changed && state.effective_mode==Mode::periodic);
        // A timeout-only edit must not restart acquisition or reset elapsed time.
        if(config_changed && !restart && state.owns_receiver && state.phase==Phase::acquiring &&
           state.effective_mode==Mode::periodic && state.acquisition_started_us>=0)
            state.acquisition_deadline_us=state.acquisition_started_us+int64_t(state.config.timeout_seconds)*second;
        if(config_changed && !restart && state.effective_mode==Mode::on_demand &&
           state.position_requested && demand_request_started_us>=0)
            state.acquisition_deadline_us=demand_request_started_us+int64_t(state.config.timeout_seconds)*second;
        if(restart){
            if(state.owns_receiver){
                if(state.phase==Phase::releasing)restart_after_release=true;
                else begin_release(true,now);
            }else idle(now,true);
        }else if(force && state.effective_mode!=Mode::continuous){
            if(state.phase==Phase::releasing)restart_after_release=true;
            else if(!state.owns_receiver)idle(now,true);
        }
    }
    void fail(esp_err_t err,bool timeout,bool fault,int64_t now){
        state.last_error=err;
        if(!attempt_has_fix)increment(state.acquisition_failures);
        if(timeout)increment(state.timeouts);
        if(fault)increment(state.receiver_faults);
        ESP_LOGW(tag,"Acquisition stopped: %s",esp_err_to_name(err));
        finish_one_shot();
        if(state.owns_receiver)begin_release(false,now);
        else idle(now,false);
    }
    // On-demand mode owns power continuously, but never requires UART output
    // while no UI or one-shot consumer needs data. The driver aggregates other
    // named consumers (e.g. TimeService) independently.
    void on_demand_loop(int64_t now){
        if(!state.owns_receiver){
            if(now<state.next_acquisition_us){schedule();return;}
            const auto err=gps::request(owner,false);
            now=scheduler::now_us();
            if(err!=ESP_OK){fail(err,false,false,now);schedule();return;}
            state.owns_receiver=true;
            state.phase=Phase::waiting;
            state.next_acquisition_us=-1;
            state.acquisition_started_us=now;state.acquisition_finished_us=-1;
            state.last_error=ESP_OK;state.release_error=ESP_OK;
            ESP_LOGI(tag,"On-demand GPS receiver requested");
        }
        const auto sample=gps::get_snapshot();now=scheduler::now_us();
        observe(sample,now);
        if(sample.state==gps::State::fault || sample.state==gps::State::stopping || sample.state==gps::State::off){
            fail(sample.last_error==ESP_OK?ESP_ERR_INVALID_STATE:sample.last_error,false,true,now);
        }else{
            if(state.position_requested && demand_request_started_us<0){
                demand_request_started_us=now;
                state.acquisition_deadline_us=now+int64_t(state.config.timeout_seconds)*second;
            }
            const bool wanted=state.position_requested || state.live_view_requested;
            if(wanted && !demand_active){
                increment(state.attempts);attempt_has_fix=false;
                state.last_error=ESP_OK;state.phase=Phase::acquiring;
                const auto err=gps::set_streaming(owner,true);
                if(err==ESP_OK)demand_active=true;
                else fail(err,false,true,now);
            }
            if(state.phase!=Phase::releasing && demand_active){
                const bool valid=fresh(sample,now);
                if(valid && (!state.position_requested || sample.position.received_at_us<=state.acquisition_deadline_us)){
                    state.last_fix_us=sample.position.received_at_us;
                    if(!attempt_has_fix){
                        attempt_has_fix=true;increment(state.acquisitions_with_fix);
                    }
                    if(state.position_requested){
                        finish_one_shot();demand_request_started_us=-1;state.acquisition_deadline_us=-1;
                    }
                    state.phase=Phase::tracking;
                }else if(state.position_requested && now>=state.acquisition_deadline_us){
                    if(!attempt_has_fix)increment(state.acquisition_failures);
                    increment(state.timeouts);state.last_error=ESP_ERR_TIMEOUT;
                    finish_one_shot();demand_request_started_us=-1;state.acquisition_deadline_us=-1;
                    state.phase=Phase::acquiring;
                }else state.phase=Phase::acquiring;
                if(!state.position_requested && !state.live_view_requested){
                    const auto err=gps::set_streaming(owner,false);
                    if(err!=ESP_OK)fail(err,false,true,now);
                    else {demand_active=false;state.phase=Phase::waiting;}
                }
            }
        }
        if(state.phase==Phase::releasing)release_owned();
        schedule();
    }
    esp_err_t set_continuous(bool value){
        portENTER_CRITICAL(&lock);const bool ready=initialized&&!power_suspended;
        if(ready){continuous_pending=true;continuous_value=value;}
        portEXIT_CRITICAL(&lock);
        if(!ready)return ESP_ERR_INVALID_STATE;
        scheduler::wake();return ESP_OK;
    }
}
void init(){
    state.initialized=true;
    state.wake_lead_ms=gps::get_snapshot().wake_lead_ms;
    portENTER_CRITICAL(&lock);published=state;initialized=true;portEXIT_CRITICAL(&lock);
    ESP_LOGI(tag,"Initialized; application GPS disabled");
}
esp_err_t configure(const Config &config){
    if(config.interval_seconds>max_interval_seconds || config.timeout_seconds<min_timeout_seconds ||
       config.timeout_seconds>max_timeout_seconds)return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&lock);const bool ready=initialized;
    if(ready){pending=config;config_pending=true;}
    portEXIT_CRITICAL(&lock);
    if(!ready)return ESP_ERR_INVALID_STATE;
    scheduler::wake();return ESP_OK;
}
esp_err_t request_position(){
    portENTER_CRITICAL(&lock);const bool ready=initialized&&!power_suspended;if(ready)position_pending=true;portEXIT_CRITICAL(&lock);
    if(!ready)return ESP_ERR_INVALID_STATE;
    scheduler::wake();return ESP_OK;
}
esp_err_t start_continuous(){return set_continuous(true);}
esp_err_t stop_continuous(){return set_continuous(false);}
esp_err_t set_live_view(bool visible){
    portENTER_CRITICAL(&lock);const bool ready=initialized&&(!power_suspended||!visible);
    const bool notify=ready&&view_value!=visible;
    if(notify){view_pending=true;view_value=visible;}
    portEXIT_CRITICAL(&lock);
    if(!ready)return ESP_ERR_INVALID_STATE;
    if(notify)scheduler::wake();
    return ESP_OK;
}
Status get_status(){
    portENTER_CRITICAL(&lock);auto copy=published;portEXIT_CRITICAL(&lock);
    const auto now=scheduler::now_us();
    age_position(copy,now,copy.position.state==PositionState::live);
    age_satellites(copy,now);age_elapsed(copy,now);return copy;
}
void set_power_suspended(bool value){
    if(power_suspended==value)return;
    portENTER_CRITICAL(&lock);power_suspended=value;portEXIT_CRITICAL(&lock);
    const auto now=scheduler::now_us();
    if(state.owns_receiver)begin_release(!value,now);
    else idle(now,!value);
    scheduler::wake();
}
void loop(){
    if(!startup::is_ready() || !state.initialized)return;
    if(power_suspended){
        const auto now=scheduler::now_us();
        if(state.owns_receiver){
            if(state.phase!=Phase::releasing)begin_release(false,now);
            if(now>=state.next_release_retry_us)release_owned();
            if(state.owns_receiver)scheduler::request_deadline(state.next_release_retry_us);
        }
        state.next_acquisition_us=-1;state.acquisition_deadline_us=-1;
        observe(gps::get_snapshot(),scheduler::now_us());publish();return;
    }
    Config config{};bool changed,continuous,requested,force,view_changed,visible;
    portENTER_CRITICAL(&lock);
    changed=config_pending;if(changed){config=pending;config_pending=false;}
    continuous=continuous_pending;requested=continuous_value;continuous_pending=false;
    force=position_pending;position_pending=false;
    view_changed=view_pending;visible=view_value;view_pending=false;
    portEXIT_CRITICAL(&lock);
    auto now=scheduler::now_us();
    if(view_changed)state.live_view_requested=visible;
    apply(config,changed,continuous,requested,force,now);
    if(state.phase==Phase::releasing){
        if(now>=state.next_release_retry_us)release_owned();
        schedule();return;
    }
    if(state.effective_mode==Mode::disabled){schedule();return;}
    if(state.effective_mode==Mode::on_demand){on_demand_loop(now);return;}
    if(!state.owns_receiver){
        if(now<state.next_acquisition_us){schedule();return;}
        increment(state.attempts);attempt_has_fix=false;
        const auto err=gps::request(owner);
        now=scheduler::now_us();
        if(err!=ESP_OK){fail(err,false,false,now);schedule();return;}
        state.owns_receiver=true;state.phase=Phase::acquiring;state.next_acquisition_us=-1;
        state.acquisition_started_us=now;state.acquisition_finished_us=-1;
        state.acquisition_deadline_us=state.effective_mode==Mode::periodic?now+int64_t(state.config.timeout_seconds)*second:-1;
        state.last_error=ESP_OK;state.release_error=ESP_OK;
        ESP_LOGI(tag,"Acquisition started (%s)",state.effective_mode==Mode::periodic?"periodic":"continuous");
    }
    const auto sample=gps::get_snapshot();now=scheduler::now_us();
    observe(sample,now); // retain accepted observation before last release
    if(sample.state==gps::State::fault || sample.state==gps::State::stopping || sample.state==gps::State::off){
        fail(sample.last_error==ESP_OK?ESP_ERR_INVALID_STATE:sample.last_error,false,true,now);
    }else if(fresh(sample,now) && (state.effective_mode!=Mode::periodic || sample.position.received_at_us<=state.acquisition_deadline_us)){
        state.last_fix_us=sample.position.received_at_us;
        if(!attempt_has_fix){
            attempt_has_fix=true;increment(state.acquisitions_with_fix);
            finish_elapsed(sample.position.received_at_us);
            ESP_LOGI(tag,"Valid position acquired; satellites=%u",unsigned(sample.position.satellites));
        }
        if(state.effective_mode==Mode::periodic){finish_one_shot();begin_release(false,now);}
        else state.phase=Phase::tracking;
    }else if(state.effective_mode==Mode::periodic && now>=state.acquisition_deadline_us){
        fail(ESP_ERR_TIMEOUT,true,false,now);
    }else state.phase=Phase::acquiring;
    if(state.phase==Phase::releasing)release_owned();
    schedule();
}
}
