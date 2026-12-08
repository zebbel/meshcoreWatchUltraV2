#include "OwnerInternal.h"
#include "SD.h"
#include "Bluetooth.h"
#include "MeshCorePower.h"
#include "MeshCorePowerInternal.h"

namespace meshcore::power {
namespace {
using namespace meshcore::owner;
Status snapshot{}; // protected by MeshCore state mutex
int64_t deadline = -1;
bool cancelled = false;
esp_err_t cancellation = ESP_ERR_INVALID_STATE;
// Owner-only restore flags; no Main I/O.
bool restore_rf = false, restore_ble = false;

void publish(Phase phase, esp_err_t error=ESP_OK, esp_err_t recovery=ESP_OK) {
    take_state();
    snapshot = {phase,error,recovery};
    if (phase == Phase::failed) {
        runtime->lifecycle_pending = false;
        cancelled = false;
        deadline = -1;
    }
    give_state();
    scheduler::wake();
}
void restore(esp_err_t reason) {
    esp_err_t rf = ESP_OK, ble = ESP_OK;
    if (restore_rf && !runtime->radio.status().available) rf = restore_radio(true);
    if (restore_ble && !runtime->companion.status().active)
        ble = activate_companion(CompanionOperation::start);
    if (restore_ble && (!runtime->companion.status().active || runtime->companion.status().hardware_fault) && ble == ESP_OK) ble = ESP_ERR_INVALID_STATE;
    if (restore_rf && !runtime->radio.status().available && rf == ESP_OK) rf = ESP_ERR_INVALID_STATE;
    restore_rf = restore_ble = false;
    runtime->bond_record_attempted = false;
    publish_radio_status();
    publish_storage_status();
    publish_companion_status();
    const auto recovery = rf != ESP_OK ? rf : ble;
    if (recovery != ESP_OK) ESP_LOGE(tag,"Coordinated shutdown recovery: %s",esp_err_to_name(recovery));
    publish(Phase::failed,reason,recovery);
}
}

bool admission_frozen_locked() { return snapshot.phase==Phase::draining || snapshot.phase==Phase::quiescent; }
bool admission_frozen() { owner::take_state();const bool frozen=admission_frozen_locked();owner::give_state();return frozen; }
Status get_status() { owner::take_state();const auto copy=snapshot;owner::give_state();return copy; }
esp_err_t begin(int64_t until) {
    if (until <= scheduler::now_us()) return ESP_ERR_INVALID_ARG;
    owner::take_state();
    const bool ready = owner::runtime && owner::status.state == meshcore::State::ready && owner::status.runtime_ready &&
        !owner::runtime->lifecycle_pending && !admission_frozen_locked();
    if (ready) { snapshot={Phase::draining,ESP_OK,ESP_OK}; deadline=until; cancelled=false; }
    owner::give_state();
    if (!ready) return ESP_ERR_INVALID_STATE;
    owner::wake_owner();
    return ESP_OK;
}
void cancel(esp_err_t reason) {
    owner::take_state();
    const bool active=admission_frozen_locked();
    if(active) {cancelled=true;cancellation=reason==ESP_OK?ESP_ERR_INVALID_STATE:reason;}
    owner::give_state();
    if(active) owner::wake_owner();
}
bool owner_parked() { return get_status().phase==Phase::quiescent; }
int64_t owner_deadline() {
    owner::take_state();const auto due=snapshot.phase==Phase::draining?deadline:-1;owner::give_state();return due;
}
bool owner_step() {
    using namespace meshcore::owner;
    take_state();
    const auto phase=snapshot.phase;
    const bool abort=cancelled;
    const auto reason=cancellation;
    const auto due=deadline;
    const bool queued=runtime->commands.size()!=0;
    give_state();
    if (phase!=Phase::draining && phase!=Phase::quiescent) return false;
    if (abort || (phase==Phase::draining && scheduler::now_us()>=due)) {
        restore(abort?reason:ESP_ERR_TIMEOUT);
        return true;
    }
    if (phase==Phase::quiescent) return true;
    if (queued || !runtime->engine.storage_safe() || runtime->radio.irq_pending() ||
        runtime->radio.deadline_us()>=0 || !runtime->companion.shutdown_idle()) return true;
    restore_rf=runtime->radio.status().available;
    restore_ble=runtime->companion.status().active;
    // Reject shared/unknown resource ownership rather than cutting rails.
    if (hardware::sd::get_consumer_count()!=0 || hardware::bluetooth::get_status().active_consumers!=(restore_ble?1U:0U)) {
        restore(ESP_ERR_INVALID_STATE);return true;
    }
    bool was=false;
    auto e=prepare_lifecycle(was,true); // original save/IRQ/radio-stop preflight
    if (e==ESP_OK && restore_ble) e=activate_companion(CompanionOperation::stop);
    if (e==ESP_OK && (hardware::sd::get_consumer_count()!=0 || hardware::bluetooth::get_status().active_consumers!=0))
        e=ESP_ERR_INVALID_STATE;
    if (e!=ESP_OK) {restore(e);return true;}
    publish_radio_status();publish_storage_status();publish_companion_status();
    // Any cancellation that raced with I/O is handled before Main may commit.
    take_state();const bool stop=cancelled;const auto why=cancellation;give_state();
    if(stop || scheduler::now_us()>=due){restore(stop?why:ESP_ERR_TIMEOUT);return true;}
    publish(Phase::quiescent);
    return true;
}
}
