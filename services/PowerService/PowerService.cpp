#include "PowerService.h"
#include "MeshCorePower.h"
#include "AXP2101.h"
#include "BHI260AP.h"
#include "CST9217.h"
#include "MIA_M10Q.h"
#include "XL9555.h"
#include "GPSService.h"
#include "TimeService.h"
#include "Scheduler.h"
#include "Startup.h"
#include "esp_heap_caps.h"
#include "esp_pm.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

namespace services::power_service {
namespace {
namespace mesh=meshcore::power;
namespace pmu=hardware::axp2101;
namespace motion=hardware::bhi260ap;
namespace touch=hardware::cst9217;
namespace gps=hardware::gps;
constexpr char tag[]="PowerService";
constexpr int64_t drain_us=30000000, cleanup_us=15000000, recovery_us=15000000, cutoff_wait_us=1000000;
portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
Status state{}, published{}; // state: Main only; published: lock-protected
bool ready=false,busy=false,pending=false;
struct Ack { bool received=false; esp_err_t error=ESP_OK; };
Ack ui_ack{};
bool mesh_started=false, services_paused=false, ui_requested=false, motion_paused=false;
motion::FeatureMask saved_motion=0;
uint32_t long_sequence=0;
bool power_seen=false,observed_any=false,previous_valid=false,previous_usb=false;
int64_t deadline=0;

bool battery_only(const pmu::BatteryState &b){return b.valid&&b.battery_present&&!b.external_power_possible;}
ShutdownPower describe_power(const pmu::BatteryState &b){
    if(battery_only(b)) return ShutdownPower::battery;
    switch(b.shutdown_power){
        case pmu::ShutdownPower::external: return ShutdownPower::external;
        case pmu::ShutdownPower::checking: return ShutdownPower::checking;
        case pmu::ShutdownPower::battery: return ShutdownPower::checking; // veto wins
        default: return ShutdownPower::unavailable;
    }
}
void publish(bool reset_ack=false,bool terminal=false){
    ++state.revision;
    portENTER_CRITICAL(&lock);
    if(reset_ack)ui_ack={};
    published=state;
    if(terminal)busy=false;
    portEXIT_CRITICAL(&lock);
}
Ack ack(){portENTER_CRITICAL(&lock);const auto a=ui_ack;portEXIT_CRITICAL(&lock);return a;}
void record_recovery(esp_err_t e){if(state.recovery_error==ESP_OK&&e!=ESP_OK)state.recovery_error=e;}
void stop_motion(){
    saved_motion=motion::get_status().requested;
    motion_paused=true;
    for(unsigned i=0;i<8;++i)if(saved_motion & (1U<<i))motion::request_enabled(static_cast<motion::Feature>(i),false);
}
void restore_motion(){
    if(!motion_paused)return;
    // Restore persistent features. Interrupted one-shot IMU requests have
    // terminal cancellation semantics; never silently issue a second sample.
    for(unsigned i=0;i<6;++i)if(saved_motion & (1U<<i))
        if(!motion::request_enabled(static_cast<motion::Feature>(i),true))record_recovery(ESP_ERR_INVALID_STATE);
}
void recover(esp_err_t e){
    state.error=e==ESP_OK?ESP_ERR_INVALID_STATE:e;
    state.phase=Phase::recovering;
    deadline=scheduler::now_us()+recovery_us;
    if(mesh_started)mesh::cancel(state.error);
    if(services_paused){gps_service::set_power_suspended(false);time_service::set_power_suspended(false);services_paused=false;}
    restore_motion();
    // Let UI restore its previous state/mode after owner-side suspension.
    state.ui_suspend_requested=false;
    publish(true);
    ESP_LOGW(tag,"Shutdown aborted: %s; restoring owners",esp_err_to_name(state.error));
    scheduler::wake();
}
void finish_failed(){
    state.phase=Phase::failed;
    state.ui_suspend_requested=false;
    mesh_started=ui_requested=motion_paused=false;
    publish(false,true);
    ESP_LOGW(tag,"Shutdown failed: %s; recovery=%s",esp_err_to_name(state.error),esp_err_to_name(state.recovery_error));
}
void quiesce(){
    state.phase=Phase::quiescing;
    deadline=scheduler::now_us()+cleanup_us;
    gps_service::set_power_suspended(true);
    time_service::set_power_suspended(true);
    services_paused=true;
    ui_requested=true;state.ui_suspend_requested=true;
    publish(true);
    scheduler::wake();
}
bool gps_off(){const auto g=gps::get_snapshot();return g.state==gps::State::off&&g.active_consumers==0&&g.power_known&&!g.powered&&!g.uart_active&&!g.sleep_guard_active;}
bool motion_off(){const auto m=motion::get_status();return !m.requested&&!m.active&&m.rail_known&&!m.rail_on&&m.state!=motion::State::starting;}
bool motion_restored(){
    if(!motion_paused)return true;
    const auto m=motion::get_status();const auto requested=saved_motion & 0x3fU;
    if((m.requested & 0x3fU)!=requested)return false;
    if(!requested)return true;
    if(m.state==motion::State::fault){record_recovery(m.last_error==ESP_OK?ESP_FAIL:m.last_error);return true;}
    return m.capabilities_known && (m.active & (requested&m.supported))==(requested&m.supported);
}
void observe(const pmu::BatteryState &b){
    bool changed=false;
    const bool only=battery_only(b);
    if(state.battery_only!=only){state.battery_only=only;changed=true;}
    const auto description=describe_power(b);
    if(state.shutdown_power!=description){state.shutdown_power=description;changed=true;}
    if(!observed_any||previous_valid!=b.valid){
        if(!b.valid){++state.invalid_power_samples;changed=true;}
        previous_valid=b.valid;observed_any=true;
    }
    if(b.valid){
        if(power_seen && b.charger_connected!=previous_usb){
            if(b.charger_connected)++state.usb_connects;else ++state.usb_disconnects;
            changed=true;
            ESP_LOGI(tag,"Normal charger indication %s; external power possible=%u",b.charger_connected?"connected":"disconnected",unsigned(b.external_power_possible));
        }
        previous_usb=b.charger_connected;power_seen=true;
    }
    const auto key=pmu::get_power_key_state();
    if(key.long_sequence!=long_sequence){
        long_sequence=key.long_sequence;
        if(state.phase==Phase::idle||state.phase==Phase::failed){
            if(++state.confirmation_sequence==0)++state.confirmation_sequence;
            changed=true; // hint only, no automatic shutdown
        }
    }
    if(changed)publish();
}
}

void init(){
    long_sequence=pmu::get_power_key_state().long_sequence;
    const auto b=pmu::get_battery_state();
    state.battery_only=battery_only(b);state.shutdown_power=describe_power(b);power_seen=b.valid;observed_any=true;previous_valid=b.valid;previous_usb=b.charger_connected;
    portENTER_CRITICAL(&lock);published=state;ready=true;portEXIT_CRITICAL(&lock);
    ESP_LOGI(tag,"Ready: 30s mesh drain, battery-only confirmed shutdown; system power management unchanged");
}
Status get_status(){portENTER_CRITICAL(&lock);auto copy=published;portEXIT_CRITICAL(&lock);return copy;}
esp_err_t request_shutdown(){
    if(!startup::is_ready()||!battery_only(pmu::get_battery_state()))return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&lock);
    const bool accepted=ready&&!busy;
    if(accepted){busy=true;pending=true;}
    portEXIT_CRITICAL(&lock);
    if(!accepted)return ESP_ERR_INVALID_STATE;
    scheduler::wake();return ESP_OK;
}
void report_ui(uint32_t id,bool suspended,esp_err_t result){
    portENTER_CRITICAL(&lock);
    const bool accept=busy&&id==published.transaction&&suspended==published.ui_suspend_requested&&
        (published.phase==Phase::quiescing||published.phase==Phase::recovering);
    if(accept)ui_ack={true,result};
    portEXIT_CRITICAL(&lock);
    if(accept)scheduler::wake();
}
void loop(){
    if(!startup::is_ready())return;
    const auto battery=pmu::get_battery_state();
    observe(battery);
    portENTER_CRITICAL(&lock);const bool request=pending;pending=false;portEXIT_CRITICAL(&lock);
    if(request){
        if(++state.transaction==0)++state.transaction;
        state.error=state.recovery_error=ESP_OK;
        state.phase=Phase::draining;deadline=scheduler::now_us()+drain_us;
        publish(true);
        const auto power_check=battery_only(battery)?pmu::validate_shutdown_power():ESP_ERR_INVALID_STATE;
        const auto e=power_check==ESP_OK?mesh::begin(deadline):power_check;
        if(e!=ESP_OK){state.error=e;finish_failed();return;}
        mesh_started=true;
        ESP_LOGI(tag,"Confirmed shutdown accepted; draining MeshCore");
    }
    const auto now=scheduler::now_us();
    if((state.phase==Phase::draining||state.phase==Phase::quiescing)&&!battery_only(battery)){
        recover(ESP_ERR_INVALID_STATE);return;
    }
    if(state.phase==Phase::draining){
        const auto m=mesh::get_status();
        if(m.phase==mesh::Phase::failed){record_recovery(m.recovery_error);recover(m.error);return;}
        if(now>=deadline){recover(ESP_ERR_TIMEOUT);return;}
        if(m.phase==mesh::Phase::quiescent){quiesce();return;}
        scheduler::request_deadline(deadline);return;
    }
    if(state.phase==Phase::quiescing){
        if(mesh::get_status().phase!=mesh::Phase::quiescent){recover(ESP_ERR_INVALID_STATE);return;}
        const auto a=ack();
        if(a.received&&a.error!=ESP_OK){recover(a.error);return;}
        if(now>=deadline){recover(ESP_ERR_TIMEOUT);return;}
        if(a.received&&!motion_paused){stop_motion();scheduler::wake();}
        const auto t=touch::get_status();
        if(a.received&&motion_paused&&gps_off()&&motion_off()&&t.state==touch::State::sleeping&&t.mode==touch::Mode::sleeping){
            // No rail is cut behind a driver. The PMU makes the final fresh
            // battery/rail check under its bus lock before its power-off write.
            const auto h=hardware::xl9555::set_haptic_enabled(false);
            if(h!=ESP_OK){recover(h);return;}
            const auto e=pmu::power_off();
            // A transport error may be ambiguous after the final PMU write.
            // Stay quiescent for the same bounded interval even on error.
            state.error=e;
            state.phase=Phase::poweroff_wait;deadline=scheduler::now_us()+cutoff_wait_us;
            publish();scheduler::request_deadline(deadline);return;
        }
        scheduler::request_deadline(deadline);return;
    }
    if(state.phase==Phase::poweroff_wait){
        if(now>=deadline){recover(state.error==ESP_OK?ESP_ERR_TIMEOUT:state.error);return;}
        scheduler::request_deadline(deadline);return;
    }
    if(state.phase==Phase::recovering){
        const auto m=mesh::get_status();const auto a=ack();
        const bool mesh_done=!mesh_started||m.phase==mesh::Phase::failed||m.phase==mesh::Phase::idle;
        if(mesh_done&&mesh_started)record_recovery(m.recovery_error);
        if(ui_requested&&a.received)record_recovery(a.error);
        const bool motion_done=motion_restored();
        if(mesh_done&&(!ui_requested||a.received)&&motion_done){finish_failed();return;}
        if(now>=deadline){record_recovery(ESP_ERR_TIMEOUT);finish_failed();return;}
        scheduler::request_deadline(deadline);
    }
}
Diagnostics get_diagnostics(){
    Diagnostics d;d.shutdown=get_status();const auto b=pmu::get_battery_state();
    d.battery_valid=b.valid;d.battery_present=b.battery_present;d.vbus=b.charger_connected;d.charging=b.charging;
    d.external_power_possible=b.external_power_possible;
    d.voltage_valid=b.voltage_valid;d.percentage_valid=b.percentage_valid;d.voltage_mv=b.voltage_mv;
    d.percentage=b.percentage;d.battery_sample_us=b.sampled_at_us;
    d.internal_free=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    d.internal_largest=heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    d.psram_free=heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    return d;
}
esp_err_t dump_pm_locks(FILE *stream){return stream?esp_pm_dump_locks(stream):ESP_ERR_INVALID_ARG;}
}
