#include "OwnerInternal.h"
#include "SD.h"
#include "Bluetooth.h"
#include "MeshCorePower.h"
#include "MeshCorePowerInternal.h"

namespace meshcore::power {
namespace {
using namespace meshcore::owner;
namespace sd=hardware::sd;
Status snapshot{}; // protected by MeshCore state mutex
int64_t deadline = -1;
bool cancelled = false;
esp_err_t cancellation = ESP_ERR_INVALID_STATE;
// Owner-only restore flags; no Main I/O.
bool restore_rf = false, restore_ble = false;

bool active(Phase phase){ return phase==Phase::draining || phase==Phase::quiescent || phase==Phase::resuming; }
bool sd_idle(){ return sd::get_state()==sd::State::off && sd::get_consumer_count()==0; }

void publish(Phase phase, esp_err_t error=ESP_OK, esp_err_t recovery=ESP_OK) {
    take_state();
    snapshot.phase=phase;snapshot.error=error;snapshot.recovery_error=recovery;
    if (phase==Phase::idle || phase==Phase::failed) {
        runtime->lifecycle_pending=false;
        cancelled=false;
        deadline=-1;
        if(phase==Phase::idle) snapshot.purpose=Purpose::none;
    }
    give_state();
    scheduler::wake();
}
void restore(esp_err_t reason) {
    esp_err_t rf=ESP_OK, ble=ESP_OK;
    if(restore_rf && !runtime->radio.status().available) rf=restore_radio(true);
    if(restore_ble && !runtime->companion.status().active) ble=activate_companion(CompanionOperation::start);
    if(restore_ble && (!runtime->companion.status().active || runtime->companion.status().hardware_fault) && ble==ESP_OK) ble=ESP_ERR_INVALID_STATE;
    if(restore_rf && !runtime->radio.status().available && rf==ESP_OK) rf=ESP_ERR_INVALID_STATE;
    restore_rf=restore_ble=false;
    runtime->bond_record_attempted=false;
    publish_radio_status();
    publish_storage_status();
    publish_companion_status();
    const auto recovery=rf!=ESP_OK ? rf : ble;
    if(recovery!=ESP_OK) ESP_LOGE(tag,"Coordinated lifecycle recovery: %s",esp_err_to_name(recovery));
    publish(reason==ESP_OK && recovery==ESP_OK ? Phase::idle : Phase::failed,reason,recovery);
}
esp_err_t start(Purpose purpose,int64_t until){
    if(until<=scheduler::now_us()) return ESP_ERR_INVALID_ARG;
    take_state();
    const bool ready=runtime && status.state==meshcore::State::ready && status.runtime_ready && !runtime->lifecycle_pending && !active(snapshot.phase);
    if(ready){ snapshot={Phase::draining,ESP_OK,ESP_OK,purpose}; deadline=until; cancelled=false; }
    give_state();
    if(!ready) return ESP_ERR_INVALID_STATE;
    wake_owner();
    return ESP_OK;
}
void resume_usb(){
    // Verification mounts without formatting, compares the original serial,
    // closes its filesystem request, and never modifies the RAM dataset.
    const auto e=runtime->store.verify_card(scheduler::now_us());
    publish_storage_status();
    if(e!=ESP_OK){
        ESP_LOGW(tag,"USB storage resume refused: %s",esp_err_to_name(e));
        publish(Phase::quiescent,e); // Still parked; allow explicit retry.
        return;
    }
    restore(ESP_OK);
}
}

bool admission_frozen_locked(){ return active(snapshot.phase); }
bool admission_frozen(){ owner::take_state();const bool frozen=admission_frozen_locked();owner::give_state();return frozen; }
Status get_status(){ owner::take_state();const auto copy=snapshot;owner::give_state();return copy; }
bool usb_storage_active(){ const auto s=get_status(); return s.purpose==Purpose::usb_storage && active(s.phase); }
esp_err_t begin(int64_t until){ return start(Purpose::shutdown,until); }
esp_err_t suspend_for_usb(int64_t until){ return start(Purpose::usb_storage,until); }
void cancel(esp_err_t reason){
    owner::take_state();
    const bool accepted=snapshot.purpose==Purpose::shutdown && admission_frozen_locked();
    if(accepted){ cancelled=true;cancellation=reason==ESP_OK ? ESP_ERR_INVALID_STATE : reason; }
    owner::give_state();
    if(accepted) owner::wake_owner();
}
esp_err_t resume_from_usb(){
    owner::take_state();
    const bool accepted=snapshot.purpose==Purpose::usb_storage && (snapshot.phase==Phase::quiescent || (snapshot.phase==Phase::draining && !cancelled));
    if(accepted){
        if(snapshot.phase==Phase::draining){ cancelled=true;cancellation=ESP_OK; }
        else { snapshot.phase=Phase::resuming;snapshot.error=snapshot.recovery_error=ESP_OK; }
    }
    owner::give_state();
    if(!accepted) return ESP_ERR_INVALID_STATE;
    owner::wake_owner();
    return ESP_OK;
}
bool owner_parked(){ const auto phase=get_status().phase; return phase==Phase::quiescent || phase==Phase::resuming; }
int64_t owner_deadline(){
    owner::take_state();const auto due=snapshot.phase==Phase::draining ? deadline : -1;owner::give_state();return due;
}
bool owner_step(){
    using namespace meshcore::owner;
    take_state();
    const auto phase=snapshot.phase;
    const auto purpose=snapshot.purpose;
    const bool abort=cancelled;
    const auto reason=cancellation;
    const auto due=deadline;
    const bool queued=runtime->commands.size()!=0;
    give_state();
    if(!active(phase)) return false;
    if(phase==Phase::resuming){
        resume_usb();
        return true;
    }
    if(abort || (phase==Phase::draining && scheduler::now_us()>=due)){
        restore(abort ? reason : ESP_ERR_TIMEOUT);
        return true;
    }
    if(phase==Phase::quiescent) return true;
    if(queued || !runtime->engine.storage_safe() || runtime->radio.irq_pending() || runtime->radio.deadline_us()>=0 || !runtime->companion.shutdown_idle()) return true;

    restore_rf=runtime->radio.status().available;
    restore_ble=runtime->companion.status().active;
    // Reject shared/unknown resource ownership rather than cutting rails.
    // A raw owner is not counted by get_consumer_count(), so also check state.
    if(!sd_idle() || hardware::bluetooth::get_status().active_consumers!=(restore_ble ? 1U : 0U)){
        restore(ESP_ERR_INVALID_STATE);return true;
    }
    if(purpose==Purpose::usb_storage && !runtime->store.status().card_known){
        restore(ESP_ERR_INVALID_STATE);return true;
    }
    bool was=false;
    auto e=prepare_lifecycle(was,true); // original save/IRQ/radio-stop preflight
    if(e==ESP_OK && restore_ble) e=activate_companion(CompanionOperation::stop);
    if(e==ESP_OK && (!sd_idle() || hardware::bluetooth::get_status().active_consumers!=0)) e=ESP_ERR_INVALID_STATE;
    if(e!=ESP_OK){ restore(e);return true; }
    publish_radio_status();publish_storage_status();publish_companion_status();
    // Cancellation and the handoff publication must be atomic. Main can only
    // take raw ownership once the quiescent publication has committed.
    take_state();
    const bool stop=cancelled;
    const auto why=cancellation;
    const bool expired=scheduler::now_us()>=due;
    if(!stop && !expired) snapshot.phase=Phase::quiescent;
    give_state();
    if(stop || expired){ restore(stop ? why : ESP_ERR_TIMEOUT);return true; }
    scheduler::wake();
    return true;
}
}
