#include "OwnerInternal.h"
#include "EventBus.h"
#include <array>
namespace meshcore::owner {
        ApplicationEventStatus application_events{}; // protected by state mutex
        // Single publisher at a time: Main during init, then the owner after
        // Startup releases. No extra task, timer, queue or allocation.
        static std::array<uint32_t,19> last_state{};
        static std::array<uint32_t,3> last_data{};
        static bool state_seen=false;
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
        MessageInboxStatus copy_inbox_status_locked(){
            MessageInboxStatus copy{};
            if(status.state==State::ready && status.runtime_ready && runtime)copy=runtime->engine.inbox_status();
            copy.last_operation=last_inbox_operation;copy.operation_revision=inbox_operation_revision;copy.operation_result=inbox_operation_result;
            return copy;
        }
        // Owner only. The published revision is the guard against a slot being
        // reused or rekeyed before the next engine-status publication. HMAC and
        // table traversal happen outside the state lock, not in UI getters.
        static void refresh_channel_identities(bool messaging_ready){
            auto &published=runtime->channel_identities;
            const auto dataset=runtime->store.status();
            if(!messaging_ready || !dataset.loaded){
                if(published.attempted){
                    take_state();published.attempted=false;published.complete=false;give_state();
                }
                return;
            }
            // No per-pass crypto or extra periodic wake. Rebuild only on the
            // first usable dataset or a new channel revision, even with BLE off.
            if(published.attempted && published.revision==dataset.channel_revision)return;
            ChannelIdentitySnapshot next{};
            next.revision=dataset.channel_revision;next.attempted=true;
            size_t count=0;
            for(size_t slot=0;slot<storage_config::max_channels;++slot){
                if(runtime->engine.channel_conversation(slot,next.ids[slot]))++count;
            }
            next.complete=count==dataset.channel_count;
            take_state();published=next;give_state();
            if(!next.complete)ESP_LOGE(tag,"Channel recipient projection incomplete; read access disabled for revision %lu",static_cast<unsigned long>(next.revision));
        }
        static bool recipients_ready_locked(){
            if(status.state!=State::ready || !status.runtime_ready || !runtime || !storage_snapshot.loaded)return false;
            const auto &ids=runtime->channel_identities;
            return ids.attempted && ids.complete && ids.revision==storage_snapshot.channel_revision;
        }
        void publish_engine_status(){
            const auto copy=runtime->engine.status();
            refresh_channel_identities(copy.messaging_ready);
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
        // Observe only the published status projection. Do not compare padded
        // structs, or include traffic counters, last signal, or TX/RX toggles.
        // Every call takes one bounded copy under the same state mutex; the
        // EventBus never runs inside that lock. Revisions are attempt markers,
        // not an atomic version of every independently sampled subsystem.
        void publish_application_events(){
            take_state();
            uint32_t flags=0;
            const bool values[]={status.runtime_ready, identity_snapshot.valid,
                status.engine.initialized,status.engine.messaging_ready,status.engine.advertisements_ready,
                storage_snapshot.loaded,storage_snapshot.card_known,storage_snapshot.release_pending,
                storage_snapshot.storage_space_valid,radio_snapshot.available,radio_snapshot.profile_selected,
                radio_snapshot.configured,companion_snapshot.active,companion_snapshot.advertising,
                companion_snapshot.connected,companion_snapshot.authenticated,companion_snapshot.ready,
                companion_snapshot.protocol_blocked,companion_snapshot.hardware_fault,recipients_ready_locked()};
            static_assert(sizeof(values)/sizeof(values[0])<=32);
            for(size_t i=0;i<sizeof(values)/sizeof(values[0]);++i)if(values[i])flags|=uint32_t(1)<<i;
            const auto radio_state=radio_snapshot.state==RadioState::transmitting?RadioState::receiving:radio_snapshot.state;
            const std::array<uint32_t,19> next_state{flags,uint32_t(status.state),uint32_t(status.last_error),
                uint32_t(identity_snapshot.last_error),uint32_t(status.engine.last_error),
                uint32_t(storage_snapshot.last_error),uint32_t(storage_snapshot.cleanup_error),storage_snapshot.dirty_files,
                uint32_t(radio_state),uint32_t(radio_snapshot.last_error),uint32_t(radio_snapshot.cleanup_error),
                radio_snapshot.operation_revision,uint32_t(radio_snapshot.operation_result),
                uint32_t(companion_snapshot.last_error),companion_snapshot.operation_revision,
                uint32_t(companion_snapshot.operation_result),companion_snapshot.connection_generation,
                companion_snapshot.session_generation,status.advert_operation_revision};
            const std::array<uint32_t,3> next_data{storage_snapshot.contact_revision,
                storage_snapshot.channel_revision,storage_snapshot.settings_revision};
            const bool state_changed=!state_seen||next_state!=last_state;
            const bool data_changed=next_data!=last_data;
            state_seen=true;last_state=next_state;last_data=next_data;
            if(state_changed)++application_events.state_revision;
            if(data_changed)++application_events.data_revision;
            const auto state_revision=application_events.state_revision;
            const auto data_event_revision=application_events.data_revision;
            give_state();
            const bool state_dropped=state_changed&&!events::publish(events::MeshCoreStateChanged{state_revision});
            const bool data_dropped=data_changed&&!events::publish(events::MeshCoreDataChanged{data_event_revision});
            if(state_dropped||data_dropped){
                take_state();
                if(state_dropped)++application_events.state_event_drops;
                if(data_dropped)++application_events.data_event_drops;
                give_state();
            }
        }
        void publish_command_completed(CommandId id){
            if(!events::publish(events::MeshCoreCommandCompleted{id})){
                take_state();++application_events.command_event_drops;give_state();
            }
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

namespace meshcore {
    void get_application_status(ApplicationStatus &out){
        using namespace owner;
        take_state();
        out.mesh=status;
        out.radio=radio_snapshot;
        out.companion=companion_snapshot;
        out.identity=identity_snapshot;
        out.storage=storage_snapshot;
        out.inbox=copy_inbox_status_locked();
        out.node_name_valid=status.state==State::ready && status.runtime_ready && runtime && storage_snapshot.loaded;
        std::memset(out.node_name,0,sizeof(out.node_name));
        if(out.node_name_valid)std::memcpy(out.node_name,runtime->store.settings().node_name,sizeof(out.node_name));
        out.channel_recipients_ready=recipients_ready_locked();
        out.events=application_events;
        give_state();
    }
    bool get_channel_recipient(size_t slot,uint32_t revision,ChannelRecipient &out){
        using namespace owner;
        if(slot>=storage_config::max_channels)return false;
        take_state();
        bool ok=false;
        if(recipients_ready_locked() && revision==storage_snapshot.channel_revision){
            const auto &id=runtime->channel_identities.ids[slot];
            ChannelInfo info{};
            if(runtime->store.channel_info(slot,info) && info.used==id.channel){
                ChannelRecipient copy{};
                copy.used=info.used;
                if(info.used){
                    std::memcpy(copy.name,info.name,sizeof(copy.name));
                    copy.conversation=id;
                }
                out=copy;ok=true;
            }
        }
        give_state();return ok;
    }
}
