#include "OwnerInternal.h"
namespace meshcore::owner {
        void publish_radio_status(){
            auto copy = runtime->radio.status();
            copy.operation_revision = operation_revision;
            copy.last_operation = last_operation;
            copy.operation_result = operation_result;
            take_state();
            radio_snapshot = copy;
            give_state();
        }
        void copy_storage_status_locked(){
            storage_snapshot=runtime->store.status();
            storage_snapshot.operation_revision=data_revision;
            storage_snapshot.last_operation=last_data_operation;
            storage_snapshot.operation_result=data_result;
        }
        void publish_engine_status(){
            const auto copy=runtime->engine.status();
            take_state();status.engine=copy;give_state();
        }
        // Called around owner-only native contact/secret-cache mutations.
        // Bounded memory/crypto work only; no radio/SD I/O.
        void publish_dataset_unlock(){copy_storage_status_locked();give_state();}
        void publish_storage_status(){
            take_state();
            copy_storage_status_locked();
            give_state();
        }
        void publish_companion_status(){
            auto copy=runtime->companion.status();copy.operation_revision=companion_revision;
            copy.last_operation=last_companion_operation;copy.operation_result=companion_result;
            take_state();companion_snapshot=copy;give_state();
        }
        void maybe_publish_ready(){
            if(!runtime->store.status().loaded)return;
            take_state();status.runtime_ready=true;give_state();
            if(ready_notification_attempted)return;
            ready_notification_attempted=true;
            const bool queued=events::publish(events::MeshCoreReady{});
            take_state();status.ready_event_queued=queued;give_state();
            if(!queued) ESP_LOGW(tag,"MeshCoreReady notification not queued");
            scheduler::wake();
        }
        void publish_inbox_events(){
            // Do not call EventBus while holding the PSRAM snapshot mutex.
            // Up to 16 staged received IDs, then one coalesced revision event.
            for(size_t n=0;n<16;++n){
                uint64_t id=0;take_state();const bool pending=runtime->engine.pop_received_notice_locked(id);give_state();
                if(!pending)break;
                if(!events::publish(events::MessageReceived{id})){
                    take_state();runtime->engine.received_event_dropped_locked();give_state();
                }
            }
            take_state();const auto revision=runtime->engine.inbox_status().revision;give_state();
            if(revision!=notified_inbox_revision){
                notified_inbox_revision=revision;
                if(!events::publish(events::MessageInboxChanged{revision})){
                    take_state();runtime->engine.changed_event_dropped_locked();give_state();
                }
            }
        }
}
