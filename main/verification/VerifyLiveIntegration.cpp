#include "VerificationSuites.h"
#include "EventBusVerification.h"
#include "OwnerVerification.h"

namespace watch_verification {
    // Run in the existing temporary verification worker. Real owner mailbox,
    // getters and service loop; no hardware commands or test RF injection.
    bool run_live_integration_verification(){
        constexpr char tag[]="LIVE_INTEGRATION_TEST";
        constexpr unsigned expected=9, rounds=8, burst=64;
        constexpr uint64_t absent_id=UINT64_MAX;
        AdvertResult r{};
        auto expect=[&](bool ok,const char *label){
            if(ok){++r.passed;ESP_LOGI(tag,"PASS: %s",label);}
            else{++r.failed;ESP_LOGE(tag,"FAIL: %s",label);}
        };
        const auto bus=events::verification::startup_queue_result();
        expect(bus.passed==events::verification::expected&&!bus.failed,"real EventBus startup saturation/recovery suite passed");
        const auto initial=get_status();
        const auto initial_store=get_storage_status();
        const auto initial_inbox=get_inbox_status();
        const auto initial_ble=get_companion_status();
        const auto initial_metrics=meshcore::verification::owner_metrics();
        const auto internal_before=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
        const auto psram_before=heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        MessageInfo probe{};
        const bool ready=initial.runtime_ready&&initial.state==State::ready&&initial_store.loaded&&initial_inbox.ready&&
            initial.commands_pending==0&&initial.commands_accepted==initial.commands_processed&&initial.engine.initialized&&
            !get_message(absent_id,probe);
        expect(ready,"owner ready, mailbox idle, nonexistent message ID confirmed");
        unsigned accepted=0,full=0,other=0,completed_rounds=0;
        bool snapshots=true,drained=ready,completion=ready;
        const auto started=scheduler::now_us();
        // Bound both attempts and time. The owner has higher priority and yields
        // after at most four commands when work remains. Do not pause it or
        // assume that all bursts necessarily fill the queue on both cores.
        const auto deadline=started+15000000;
        if(ready){
            for(unsigned round=0;round<rounds&&drained;++round){
                unsigned round_accepted=0;
                const auto before=get_status();const auto before_metrics=meshcore::verification::owner_metrics();
                const auto before_inbox=get_inbox_status();
                for(unsigned i=0;i<burst;++i){
                    const auto rc=mark_message_read(absent_id);
                    if(rc==ESP_OK){++accepted;++round_accepted;}
                    else if(rc==ESP_ERR_NO_MEM)++full;
                    else ++other;
                }
                bool done=false;
                while(scheduler::now_us()<deadline){
                    // Read the service-completion counter first. A later
                    // inbox snapshot cannot predate the completed owner pass.
                    const auto metrics=meshcore::verification::owner_metrics();
                    const auto state=get_status();const auto in=get_inbox_status();const auto store=get_storage_status();
                    snapshots=snapshots&&state.state==State::ready&&state.runtime_ready&&state.commands_pending<=16&&
                        in.ready&&in.count<=in.capacity&&in.unread_count<=in.count&&in.unsynced_count<=in.count&&
                        in.conversation_count<=in.count&&store.loaded&&store.contact_count<=storage_config::max_contacts&&
                        store.channel_count<=storage_config::max_channels;
                    if(state.commands_pending==0&&uint32_t(state.commands_processed-before.commands_processed)>=round_accepted&&
                        metrics.commands_serviced-before_metrics.commands_serviced>=round_accepted){
                        done=true;
                        completion=completion&&round_accepted>0&&in.last_operation==InboxOperation::mark_message_read&&
                            in.operation_result==ESP_ERR_NOT_FOUND&&uint32_t(in.operation_revision-before_inbox.operation_revision)==round_accepted;
                        break;
                    }
                    vTaskDelay(1);
                }
                drained=drained&&done;
                if(done)++completed_rounds;
                // Keep the fixture cooperative even when the owner drains
                // before the first status sample. No new permanent polling.
                vTaskDelay(1);
            }
        }
        const auto final=get_status();const auto final_inbox=get_inbox_status();
        const auto final_metrics=meshcore::verification::owner_metrics();
        const auto final_ble=get_companion_status();
        const auto final_store=get_storage_status();
        expect(ready&&completed_rounds==rounds&&accepted+full+other==rounds*burst&&accepted>=rounds&&other==0&&final_metrics.queue_high_water<=16,
            "bounded public command bursts: only accepted or full-mailbox results");
        expect(full>0&&final_metrics.queue_high_water==16&&uint32_t(final_metrics.queue_full_rejections-initial_metrics.queue_full_rejections)>=full,
            "actual owner queue saturation and full-rejection instrumentation observed");
        expect(drained&&completion&&uint32_t(final.commands_processed-initial.commands_processed)==accepted&&
            uint32_t(final.commands_accepted-initial.commands_accepted)==accepted&&final.commands_pending==0&&
            uint32_t(final_inbox.operation_revision-initial_inbox.operation_revision)==accepted&&!get_message(absent_id,probe),
            "all accepted no-op read commands complete exactly once with NOT_FOUND");
        expect(final_metrics.commands_serviced-initial_metrics.commands_serviced==accepted&&
            final_metrics.backlogged_passes>initial_metrics.backlogged_passes&&final_metrics.max_commands_per_pass<=4&&
            final_metrics.backlogged_engine_passes-initial_metrics.backlogged_engine_passes==final_metrics.backlogged_passes-initial_metrics.backlogged_passes&&
            final_metrics.backlogged_ble_passes-initial_metrics.backlogged_ble_passes==final_metrics.backlogged_passes-initial_metrics.backlogged_passes&&
            final_metrics.engine_passes>initial_metrics.engine_passes&&final_metrics.ble_passes>initial_metrics.ble_passes&&
            final_metrics.ble_passes-initial_metrics.ble_passes==final_metrics.service_passes-initial_metrics.service_passes,
            "owner drains bounded batches and executes engine/BLE service between batches");
        expect(ready&&snapshots&&drained,"public snapshot bounds maintained during actual owner workload");
        expect(final_metrics.acquisitions>initial_metrics.acquisitions&&final_metrics.max_hold_us>0&&
            final_metrics.max_hold_us>=initial_metrics.max_hold_us&&final_metrics.max_wait_us>=initial_metrics.max_wait_us,
            "snapshot mutex acquisition and held-interval timing recorded");
        expect(ready&&final.runtime_psram_bytes==initial.runtime_psram_bytes&&final.engine.psram_bytes==initial.engine.psram_bytes&&
            final.engine.pool_capacity==32&&final.engine.pool_free<=final.engine.pool_capacity&&
            final.engine.pool_invalid_operations==initial.engine.pool_invalid_operations&&final_store.loaded,
            "runtime allocations and live packet ownership invariants preserved");
        ESP_LOGI(tag,"Owner workload attempts=%u accepted=%u full=%u other=%u rounds=%u elapsed=%lld us; high_water=%lu max_batch=%lu",
            accepted+full+other,accepted,full,other,completed_rounds,static_cast<long long>(scheduler::now_us()-started),
            static_cast<unsigned long>(final_metrics.queue_high_water),static_cast<unsigned long>(final_metrics.max_commands_per_pass));
        ESP_LOGI(tag,"Service deltas total=%llu engine=%llu BLE=%llu backlog=%llu; BLE RX commands delta=%lu (observed, not generated by fixture)",
            static_cast<unsigned long long>(final_metrics.service_passes-initial_metrics.service_passes),
            static_cast<unsigned long long>(final_metrics.engine_passes-initial_metrics.engine_passes),
            static_cast<unsigned long long>(final_metrics.ble_passes-initial_metrics.ble_passes),
            static_cast<unsigned long long>(final_metrics.backlogged_passes-initial_metrics.backlogged_passes),
            static_cast<unsigned long>(uint32_t(final_ble.frames_received-initial_ble.frames_received)));
        ESP_LOGI(tag,"Mutex since startup acquisitions=%llu max_held=%llu us max_wait=%llu us (wall time; includes scheduling/instrumentation)",
            static_cast<unsigned long long>(final_metrics.acquisitions),static_cast<unsigned long long>(final_metrics.max_hold_us),
            static_cast<unsigned long long>(final_metrics.max_wait_us));
        ESP_LOGI(tag,"Heap observations internal=%u->%u PSRAM=%u->%u owner_stack_free=%lu bytes (not a leak proof)",
            unsigned(internal_before),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),
            unsigned(psram_before),unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)),
            static_cast<unsigned long>(final.stack_high_watermark_bytes));
        ESP_LOGI(tag,"FINISHED passed=%u failed=%u expected=%u (real owner, no RF or persistent changes requested)",r.passed,r.failed,expected);
        return r.passed==expected&&!r.failed;
    }
}
