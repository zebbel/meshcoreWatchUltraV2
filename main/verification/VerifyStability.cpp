#include "VerificationSuites.h"
#include "OwnerVerification.h"

namespace watch_verification {
    // Finite repeat workload on the real owner; no persistent edits, RF TX,
    // synthetic BLE traffic or extra task. The interactive live-sync fixture
    // runs later from Main when its existing opt-in flag is enabled.
    bool run_stability_verification(){
        constexpr char tag[]="STABILITY_TEST";
        constexpr unsigned expected=6, rounds=6, burst=64;
        constexpr uint64_t absent_id=UINT64_MAX;
        constexpr int64_t duration_us=12000000, deadline_us=20000000;
        AdvertResult r{};
        auto expect=[&](bool ok,const char *label){
            if(ok){++r.passed;ESP_LOGI(tag,"PASS: %s",label);}
            else{++r.failed;ESP_LOGE(tag,"FAIL: %s",label);}
        };
        const auto initial=get_status();const auto storage_before=get_storage_status();
        const auto inbox_before=get_inbox_status();const auto ble_before=get_companion_status();
        const auto metrics_before=meshcore::verification::owner_metrics();
        const auto psram_before=heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        const auto internal_before=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
        auto psram_min=psram_before;auto internal_min=internal_before;
        MessageInfo probe{};
        const bool ready=initial.state==State::ready&&initial.runtime_ready&&storage_before.loaded&&inbox_before.ready&&
            initial.commands_pending==0&&initial.commands_accepted==initial.commands_processed&&!get_message(absent_id,probe);
        expect(ready,"owner and dataset ready; no outstanding commands or fixture message ID");
        const auto start=scheduler::now_us();const auto end=start+duration_us;const auto deadline=start+deadline_us;
        unsigned accepted=0,full=0,other=0,completed=0,samples=0;
        bool bounds=true,terminal=ready,drained=ready;
        auto sample=[&](){
            const auto s=get_status();const auto in=get_inbox_status();const auto store=get_storage_status();
            bounds=bounds&&s.state==State::ready&&s.runtime_ready&&s.commands_pending<=16&&
                s.engine.initialized&&s.engine.pool_capacity==32&&s.engine.pool_free<=32&&
                s.engine.pool_invalid_operations==initial.engine.pool_invalid_operations&&
                s.runtime_psram_bytes==initial.runtime_psram_bytes&&s.engine.psram_bytes==initial.engine.psram_bytes&&
                in.ready&&in.count<=in.capacity&&in.unread_count<=in.count&&in.unsynced_count<=in.count&&
                in.conversation_count<=in.count&&store.loaded&&store.contact_count<=storage_config::max_contacts&&
                store.channel_count<=storage_config::max_channels;
            const auto p=heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            const auto h=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
            if(p<psram_min)psram_min=p;
            if(h<internal_min)internal_min=h;
            ++samples;
        };
        if(ready){
            for(unsigned round=0;round<rounds&&drained;++round){
                // Spread six bursts over twelve seconds; sample during the
                // intervening idle/phone work, not only while the FIFO is full.
                const auto due=start+int64_t(round)*duration_us/rounds;
                while(scheduler::now_us()<due){sample();vTaskDelay(pdMS_TO_TICKS(100)+1);}
                if(scheduler::now_us()>=deadline){drained=false;break;}
                const auto before=get_status();const auto previous=get_inbox_status();
                const auto before_metrics=meshcore::verification::owner_metrics();
                unsigned admitted=0;
                for(unsigned i=0;i<burst;++i){
                    const auto e=mark_message_read(absent_id);
                    if(e==ESP_OK){++admitted;++accepted;}
                    else if(e==ESP_ERR_NO_MEM)++full;
                    else ++other;
                }
                bool done=false;
                while(scheduler::now_us()<deadline){
                    const auto metrics=meshcore::verification::owner_metrics();
                    const auto s=get_status();const auto in=get_inbox_status();sample();
                    if(!s.commands_pending&&uint32_t(s.commands_processed-before.commands_processed)>=admitted&&
                        metrics.commands_serviced-before_metrics.commands_serviced>=admitted){
                        terminal=terminal&&admitted>0&&in.last_operation==InboxOperation::mark_message_read&&
                            in.operation_result==ESP_ERR_NOT_FOUND&&uint32_t(in.operation_revision-previous.operation_revision)==admitted;
                        done=true;break;
                    }
                    vTaskDelay(1);
                }
                drained=drained&&done;
                if(done)++completed;
            }
            while(drained&&scheduler::now_us()<end){sample();vTaskDelay(pdMS_TO_TICKS(100)+1);}
        }
        const auto final=get_status();const auto final_inbox=get_inbox_status();
        const auto final_store=get_storage_status();const auto final_ble=get_companion_status();
        const auto metrics=meshcore::verification::owner_metrics();
        const auto psram_after=heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        const auto internal_after=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
        expect(ready&&drained&&completed==rounds&&accepted+full+other==rounds*burst&&other==0&&scheduler::now_us()<deadline,
            "all timed command bursts complete before deadline");
        expect(terminal&&accepted>=rounds&&uint32_t(final.commands_accepted-initial.commands_accepted)==accepted&&
            uint32_t(final.commands_processed-initial.commands_processed)==accepted&&
            uint32_t(final_inbox.operation_revision-inbox_before.operation_revision)==accepted&&!final.commands_pending&&!get_message(absent_id,probe),
            "all accepted read probes complete once with NOT_FOUND; no synthetic message retained");
        expect(bounds&&samples>=rounds&&final.runtime_ready&&final_store.loaded&&final.engine.pool_invalid_operations==initial.engine.pool_invalid_operations,
            "repeated live snapshots preserve dataset, inbox and packet bounds");
        expect(metrics.commands_serviced-metrics_before.commands_serviced==accepted&&metrics.engine_passes>metrics_before.engine_passes&&
            metrics.ble_passes>metrics_before.ble_passes&&metrics.max_commands_per_pass<=4&&metrics.queue_high_water<=16,
            "owner continues bounded service during repeated workload");
        // Bounded resource sanity, not an arbitrary exact heap equality test:
        // actual phone callbacks and radio activity can legitimately allocate.
        expect(psram_min>0&&internal_min>0&&psram_after>0&&internal_after>0&&final.stack_high_watermark_bytes>0&&
            final.runtime_psram_bytes==initial.runtime_psram_bytes&&final.engine.psram_bytes==initial.engine.psram_bytes,
            "runtime allocations unchanged; heap and owner stack remain available");
        ESP_LOGI(tag,"rounds=%u attempts=%u accepted=%u full=%u other=%u samples=%u elapsed=%lld us",completed,accepted+full+other,accepted,full,other,samples,static_cast<long long>(scheduler::now_us()-start));
        ESP_LOGI(tag,"heap internal start/min/end=%u/%u/%u PSRAM=%u/%u/%u owner_stack_free=%lu",unsigned(internal_before),unsigned(internal_min),unsigned(internal_after),unsigned(psram_before),unsigned(psram_min),unsigned(psram_after),static_cast<unsigned long>(final.stack_high_watermark_bytes));
        ESP_LOGI(tag,"BLE commands delta=%lu generation start/end=%lu/%lu; RF RX not generated; heap observations are not a leak proof",static_cast<unsigned long>(uint32_t(final_ble.frames_received-ble_before.frames_received)),static_cast<unsigned long>(ble_before.connection_generation),static_cast<unsigned long>(final_ble.connection_generation));
        ESP_LOGI(tag,"FINISHED passed=%u failed=%u expected=%u",r.passed,r.failed,expected);
        return r.passed==expected&&!r.failed;
    }
}
