#include "OwnerInternal.h"
#ifdef MESHCORE_VERIFY_INTEGRATION
#include "OwnerVerification.h"
#endif
namespace meshcore {
    namespace owner {
        constexpr size_t stack_bytes = 16 * 1024;
        constexpr UBaseType_t priority = 5;
        constexpr size_t command_budget = 4;
        constexpr int64_t no_deadline = std::numeric_limits<int64_t>::max();
        // ESP-IDF task creation and stack watermark use bytes, unlike vanilla FreeRTOS.
        static_assert(stack_bytes % sizeof(StackType_t) == 0);
        alignas(16) DRAM_ATTR StackType_t stack_storage[stack_bytes / sizeof(StackType_t)]{};
        DRAM_ATTR StaticTask_t task_storage{};
        // All callers are tasks. Never access external RAM under an ISR spinlock.
        // Static internal mutex covers only bounded copies / RAM mutations, not I/O.
        StaticSemaphore_t state_mutex_storage{};
        SemaphoreHandle_t state_mutex = nullptr;
#ifdef MESHCORE_VERIFY_INTEGRATION
        // These fields are accessed only with state_mutex held. Timestamp
        // immediately after acquisition and before release, not around a getter.
        verification::OwnerMetrics owner_probe{};
        int64_t hold_started=0;
        void take_state(){
            if(!state_mutex)return;
            const auto requested=scheduler::now_us();
            if(xSemaphoreTake(state_mutex,portMAX_DELAY)!=pdTRUE)std::abort();
            hold_started=scheduler::now_us();
            ++owner_probe.acquisitions;
            owner_probe.max_wait_us=std::max(owner_probe.max_wait_us,uint64_t(hold_started-requested));
        }
        void give_state(){
            if(!state_mutex)return;
            const auto elapsed=uint64_t(scheduler::now_us()-hold_started);
            owner_probe.max_hold_us=std::max(owner_probe.max_hold_us,elapsed);
            xSemaphoreGive(state_mutex);
        }
#else
        void take_state(){ if(state_mutex && xSemaphoreTake(state_mutex,portMAX_DELAY)!=pdTRUE) std::abort(); }
        void give_state(){ if(state_mutex) xSemaphoreGive(state_mutex); }
#endif
        TaskHandle_t worker = nullptr;
        Status status{};
#ifdef MESHCORE_VERIFY_LIVE_SYNC
        verification::LiveSyncResult live_sync_snapshot{};
#endif
        RadioStatus radio_snapshot{};
        IdentityInfo identity_snapshot{};
        StorageStatus storage_snapshot{};
        uint32_t data_revision = 0;
        uint32_t inbox_operation_revision=0;
        InboxOperation last_inbox_operation=InboxOperation::none;
        esp_err_t inbox_operation_result=ESP_OK;
        uint32_t notified_inbox_revision=0; // owner only
        DataOperation last_data_operation = DataOperation::none;
        esp_err_t data_result = ESP_OK;
        uint32_t operation_revision = 0;
        RadioOperation last_operation = RadioOperation::none;
        esp_err_t operation_result = ESP_OK;
        CompanionStatus companion_snapshot{};
        CompanionPlatform platform{};
        uint32_t companion_revision=0;
        bool ready_notification_attempted=false; // owner only
        CompanionOperation last_companion_operation=CompanionOperation::none;
        esp_err_t companion_result=ESP_OK;
        Runtime *runtime=nullptr;
        void wake_owner(){ if(worker) xTaskNotifyGive(worker); }
        void log_memory(const char *phase){
            ESP_LOGI(tag,"%s: MeshCore PSRAM=%u bytes; internal free=%u largest=%u; PSRAM free=%u",phase,
                unsigned(sizeof(Runtime)),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),
                unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),
                unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)));
        }

        esp_err_t submit_command(const Command &command){
            TaskHandle_t target = nullptr;
            esp_err_t result = ESP_OK;
            take_state();
            if(status.state != State::ready || worker == nullptr || runtime->lifecycle_pending){
                result = ESP_ERR_INVALID_STATE;
            }else if(!storage_snapshot.loaded && command.data.operation != DataOperation::reload &&
                     command.operation != RadioOperation::stop && command.companion != CompanionOperation::stop){
                result = ESP_ERR_INVALID_STATE;
            }else if(!runtime->commands.push(command)){
                result = ESP_ERR_NO_MEM;
#ifdef MESHCORE_VERIFY_INTEGRATION
                ++owner_probe.queue_full_rejections;
#endif
            }else{
                ++status.commands_accepted;
                status.commands_pending = runtime->commands.size();
                target = worker;
#ifdef MESHCORE_VERIFY_INTEGRATION
                owner_probe.queue_high_water=std::max(owner_probe.queue_high_water,uint32_t(status.commands_pending));
#endif
            }
            if(result != ESP_OK) ++status.commands_rejected;
            give_state();
            // Enqueue before signalling. The retained notification closes the wait race.
            if(target != nullptr) xTaskNotifyGive(target);
            return result;
        }

        TickType_t wait_ticks(int64_t deadline){
            if(deadline == no_deadline) return portMAX_DELAY;
            const int64_t remaining = deadline - scheduler::now_us();
            if(remaining <= 0) return 0;
            constexpr uint64_t max_ticks = static_cast<uint64_t>(portMAX_DELAY) - 1;
            constexpr uint64_t rate = configTICK_RATE_HZ;
            constexpr uint64_t us_per_second = 1000000;
            const uint64_t us = static_cast<uint64_t>(remaining);
            const uint64_t seconds = us / us_per_second;
            if(seconds > max_ticks / rate) return static_cast<TickType_t>(max_ticks);
            const uint64_t ticks = seconds * rate + ((us % us_per_second) * rate + us_per_second - 1) / us_per_second;
            return static_cast<TickType_t>(ticks > max_ticks ? max_ticks : ticks);
        }

        void worker_main(void *){
            startup::wait();
            take_state();
            status.state = State::initializing;
            give_state();
            // Seed before any RF/ADC consumer is active; use only the RAM DRBG afterward.
            runtime->rng.seed();
            IdentityInfo info{};
            auto identity_error=recover_pending_reset();
            if(identity_error==ESP_OK)identity_error=storage::load_or_create_identity(runtime->identity,runtime->rng,info);
            if(identity_error==ESP_OK)identity_error=storage::load_device_preferences(runtime->prefs);
            runtime->boot_pin=runtime->prefs.pin;runtime->engine.set_cli_timezone(runtime->prefs.timezone);
            take_state();
            identity_snapshot=info;
            give_state();
            if(identity_error!=ESP_OK){
                ESP_LOGE(tag,"Startup identity/preferences/reset unavailable: %s; mesh runtime disabled",esp_err_to_name(identity_error));
                const auto watermark=uxTaskGetStackHighWaterMark(nullptr);
                take_state();
                status.state=State::fault; status.last_error=identity_error;
                status.stack_high_watermark_bytes=watermark;
                give_state();
                scheduler::wake();
                for(;;) ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            }
            ESP_LOGI(tag,"Identity %s (NVS)",info.created_on_boot?"created":"loaded");
            runtime->engine.prepare(runtime->identity,platform.read_utc,take_state,publish_dataset_unlock);
            runtime->engine.set_telemetry_reader([](const NodeSettings &settings,uint8_t allowed){return telemetry::sample(platform,settings,allowed);});
            const auto storage_error=load_dataset();
            publish_storage_status();
            publish_radio_status();
            publish_companion_status();
            publish_engine_status();
            if(storage_error!=ESP_OK) ESP_LOGW(tag,"SD unavailable; LoRa and BLE inactive until successful reload");
            const auto watermark = uxTaskGetStackHighWaterMark(nullptr);
            take_state();
            status.state = State::ready;
            status.runtime_ready=runtime->store.status().loaded;
            status.stack_high_watermark_bytes = watermark;
            give_state();
            maybe_publish_ready();
            ESP_LOGI(tag,"Task ready (identity valid, SD loaded=%u; LoRa=%u BLE=%u)",unsigned(runtime->store.status().loaded),
                unsigned(runtime->radio.status().available),unsigned(runtime->companion.status().active));
            scheduler::wake();
            auto host=make_host();

            for(;;){
#ifdef MESHCORE_VERIFY_INTEGRATION
                uint32_t processed_this_pass=0;
#endif
                for(size_t i = 0; !runtime->lifecycle_pending && i < command_budget; ++i){
                    Command command{};
                    take_state();
                    const bool available = runtime->commands.pop(command);
                    status.commands_pending = runtime->commands.size();
                    give_state();
                    if(!available) break;
                    dispatch(command);
                    meshcore_port::crypto::wipe(&command.data, sizeof(command.data));
                    take_state();
                    ++status.commands_processed;
#ifdef MESHCORE_VERIFY_INTEGRATION
                    ++processed_this_pass;
#endif
                    give_state();
                    publish_radio_status();
                    publish_storage_status();
                    publish_companion_status();
                    maybe_publish_ready();
                    scheduler::wake(); // lifecycle completion; not per-packet data
                }
                // Dispatcher owns both RX and TX; never release its held packet
                // through the former raw-stage completion path.
                runtime->companion.check_advanced_session(host);
#ifdef MESHCORE_VERIFY_INTEGRATION
                const bool engine_serviced=!runtime->lifecycle_pending&&runtime->engine.initialized();
                if(engine_serviced)runtime->engine.service(scheduler::now_us());
#else
                if(!runtime->lifecycle_pending&&runtime->engine.initialized()) runtime->engine.service(scheduler::now_us());
#endif
                publish_engine_status();
                publish_radio_status();
                const bool ble_work=runtime->companion.service(host,scheduler::now_us());
                complete_lifecycle();
                remember_current_bond();
                publish_inbox_events();
                publish_companion_status();
                publish_engine_status();
                publish_radio_status();
                // Avoid blocking on SD while TX or a pending RX needs the owner.
                // Storage deadlines are absolute; no clean-data polling.
                const auto now=scheduler::now_us();
                auto sd_deadline=runtime->store.deadline_us();
                if(sd_deadline>=0 && now>=sd_deadline && !runtime->radio.irq_pending() && runtime->radio.deadline_us()<0 && runtime->engine.storage_safe()){
                    runtime->store.service(now);
                    publish_storage_status();
                    scheduler::wake();
                    sd_deadline=runtime->store.deadline_us();
                }
                const auto tx_deadline = runtime->radio.deadline_us();
                // Driver deadline can already be elapsed while Dispatcher settles TX.
                int64_t deadline = tx_deadline >= 0 && tx_deadline>scheduler::now_us() ? tx_deadline : no_deadline;
                // Defer a due SD write while Dispatcher owns packets or a private
                // ACK window is open. The RF/engine deadlines and IRQ wake the owner.
                // Do not turn a deferred write into an already-due polling loop.
                if(sd_deadline>=0 && !((tx_deadline>=0 || !runtime->engine.storage_safe()) && sd_deadline<=scheduler::now_us())) deadline=std::min(deadline,sd_deadline);
                const auto companion_deadline=runtime->companion.deadline_us();
                if(companion_deadline>=0)deadline=std::min(deadline,companion_deadline);
                const auto engine_deadline=runtime->engine.deadline_us();
                if(engine_deadline>=0)deadline=std::min(deadline,engine_deadline);
                const auto free_stack = uxTaskGetStackHighWaterMark(nullptr);
                take_state();
                status.stack_high_watermark_bytes = free_stack;
                const bool pending = runtime->commands.size() != 0;
#ifdef MESHCORE_VERIFY_INTEGRATION
                ++owner_probe.service_passes;
                owner_probe.commands_serviced+=processed_this_pass;
                if(engine_serviced)++owner_probe.engine_passes;
                ++owner_probe.ble_passes;
                if(pending){
                    ++owner_probe.backlogged_passes;
                    if(engine_serviced)++owner_probe.backlogged_engine_passes;
                    ++owner_probe.backlogged_ble_passes;
                }
                owner_probe.max_commands_per_pass=std::max(owner_probe.max_commands_per_pass,processed_this_pass);
#endif
                give_state();
                if(pending || ble_work || runtime->radio.irq_pending()){
                    // A sustained backlog must not monopolize the CPU. No idle polling.
                    vTaskDelay(1);
                    continue;
                }
                const TickType_t ticks = wait_ticks(deadline);
                if(ticks == 0){ vTaskDelay(1); continue; } // due work with fairness
                ulTaskNotifyTake(pdTRUE, ticks);
            }
        }
    }

    using namespace owner;
    namespace detail {
        void init_task(const CompanionPlatform &callbacks){
            if(!state_mutex)state_mutex=xSemaphoreCreateMutexStatic(&state_mutex_storage);
            if(!state_mutex){status.state=State::fault;status.last_error=ESP_ERR_NO_MEM;return;}
            take_state();
            if(status.state != State::off){
                give_state();
                return;
            }
            status.state = State::waiting_for_startup;
            give_state();
            // Allocate once, before the worker can run. No internal-RAM fallback.
            void *memory=heap_caps_malloc(sizeof(Runtime),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            if(!memory){take_state();status.state=State::fault;status.last_error=ESP_ERR_NO_MEM;give_state();
                ESP_LOGE(tag,"PSRAM runtime allocation failed; MeshCore disabled");return;}
            runtime=new(memory) Runtime{};platform=callbacks;
            take_state();status.runtime_psram_bytes=sizeof(Runtime);give_state();
            log_memory("Runtime allocated");
            const auto created = xTaskCreateStatic(worker_main, "MeshCore", stack_bytes, nullptr, priority, stack_storage, &task_storage);
            take_state();
            worker = created;
            if(created == nullptr){
                status.state = State::fault;
                status.last_error = ESP_ERR_NO_MEM;
            }
            give_state();
            if(created == nullptr){runtime->~Runtime();heap_caps_free(runtime);runtime=nullptr;
                take_state();status.runtime_psram_bytes=0;give_state();
                ESP_LOGE(tag,"Task creation failed; MeshCore disabled");}
            else ESP_LOGI(tag, "Task created (unpinned, stack=%u bytes, priority=%u)", static_cast<unsigned>(stack_bytes), static_cast<unsigned>(priority));
        }
        esp_err_t configure_platform(const CompanionPlatform &callbacks){
            take_state();
            if(status.state!=State::waiting_for_startup){give_state();return ESP_ERR_INVALID_STATE;}
            platform=callbacks;give_state();return ESP_OK;
        }
        void wake_worker(){wake_owner();}
        esp_err_t submit_companion(CompanionOperation op){Command command{};command.companion=op;return submit_command(command);}
        CompanionStatus companion_status(){take_state();const auto copy=companion_snapshot;give_state();return copy;}
        esp_err_t submit_advert(bool flood){Command command{};command.advert=true;command.flood=flood;return submit_command(command);}
        esp_err_t submit_radio(RadioOperation operation, const RadioConfig &config){
            Command command{}; command.operation=operation; command.config=config;
            return submit_command(command);
        }
        esp_err_t submit_data(const DataCommand &data){
            Command command{}; command.data=data;
            const auto result=submit_command(command);
            meshcore_port::crypto::wipe(&command.data,sizeof(command.data));
            return result;
        }
        esp_err_t submit_inbox(const InboxCommand &inbox){Command c{};c.inbox=inbox;return submit_command(c);}
        MessageInboxStatus inbox_status(){
            take_state();MessageInboxStatus copy{};
            if(status.state==State::ready && status.runtime_ready && runtime)copy=runtime->engine.inbox_status();
            copy.last_operation=last_inbox_operation;copy.operation_revision=inbox_operation_revision;copy.operation_result=inbox_operation_result;
            give_state();return copy;
        }
        bool message_snapshot(uint64_t id,MessageInfo &out){
            take_state();const bool ok=status.state==State::ready && status.runtime_ready && runtime && runtime->engine.message(id,out);give_state();return ok;
        }
        bool conversation_snapshot(size_t index,uint32_t revision,ConversationInfo &out){
            take_state();const bool ok=status.state==State::ready && status.runtime_ready && runtime && runtime->engine.conversation(index,revision,out);give_state();return ok;
        }
        bool messages_snapshot(const ConversationId &id,uint64_t before,MessageInfo *out,size_t cap,uint32_t revision,size_t &written){
            written=0;take_state();const bool ok=status.state==State::ready && status.runtime_ready && runtime && runtime->engine.messages(id,before,out,cap,revision,written);give_state();return ok;
        }
        IdentityInfo identity_info(){
            take_state(); const auto copy=identity_snapshot; give_state(); return copy;
        }
        StorageStatus storage_status(){
            take_state(); const auto copy=storage_snapshot; give_state(); return copy;
        }
        bool settings_snapshot(NodeSettings &out){
            take_state();
            const bool valid=storage_snapshot.loaded;
            if(valid) out=runtime->store.settings();
            give_state(); return valid;
        }
        bool contact_snapshot(size_t index,uint32_t revision,ContactRecord &out){
            take_state();
            const bool valid=storage_snapshot.loaded && storage_snapshot.contact_revision==revision && runtime->store.contact_at(index,out);
            give_state(); return valid;
        }
        bool channel_snapshot(size_t index,uint32_t revision,ChannelInfo &out){
            take_state();
            const bool valid=storage_snapshot.loaded && storage_snapshot.channel_revision==revision && runtime->store.channel_info(index,out);
            give_state(); return valid;
        }
        RadioStatus radio_status(){
            take_state();
            const RadioStatus copy = radio_snapshot;
            give_state();
            return copy;
        }
        Status task_status(){
            take_state();
            const Status copy = status;
            give_state();
            return copy;
        }
    }
#ifdef MESHCORE_VERIFY_INTEGRATION
    namespace verification {
        OwnerMetrics owner_metrics(){take_state();const auto copy=owner_probe;give_state();return copy;}
    }
#endif
#ifdef MESHCORE_VERIFY_LIVE_SYNC
    namespace verification {
        esp_err_t inject_public_message(uint8_t step,int64_t deadline_us){
            if(step<1 || step>3 || deadline_us<=scheduler::now_us())return ESP_ERR_INVALID_ARG;
            Command c{};c.live_sync_step=step;c.live_sync_due=deadline_us;return submit_command(c);
        }
        LiveSyncResult live_sync_result(){take_state();const auto copy=live_sync_snapshot;give_state();return copy;}
    }
#endif

}
