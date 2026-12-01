#include "MeshCoreTask.h"
#include "LiveSyncVerification.h"
#include "CommandQueue.h"
#include "RadioAdapter.h"
#include "RandomAdapter.h"
#include "MeshIdentityStore.h"
#include "MeshCoreStorage.h"
#include "CompanionProtocol.h"
#include "MeshCoreEngine.h"
#include "esp_heap_caps.h"
#include <new>
#include <cstdlib>
#include "CryptoSupport.h"
#include <algorithm>
#include <cstring>
#include "Startup.h"
#include "Scheduler.h"
#include "EventBus.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <limits>

namespace meshcore {
    namespace {
        constexpr char tag[] = "MeshCore";
        constexpr size_t stack_bytes = 16 * 1024;
        constexpr UBaseType_t priority = 5;
        constexpr size_t queue_capacity = 16, command_budget = 4;
        constexpr int64_t no_deadline = std::numeric_limits<int64_t>::max();
        // ESP-IDF task creation and stack watermark use bytes, unlike vanilla FreeRTOS.
        static_assert(stack_bytes % sizeof(StackType_t) == 0);
        alignas(16) DRAM_ATTR StackType_t stack_storage[stack_bytes / sizeof(StackType_t)]{};
        DRAM_ATTR StaticTask_t task_storage{};
        // All callers are tasks. Never access external RAM under an ISR spinlock.
        // Static internal mutex covers only bounded copies / RAM mutations, not I/O.
        StaticSemaphore_t state_mutex_storage{};
        SemaphoreHandle_t state_mutex = nullptr;
        void take_state(){ if(state_mutex && xSemaphoreTake(state_mutex,portMAX_DELAY)!=pdTRUE) std::abort(); }
        void give_state(){ if(state_mutex) xSemaphoreGive(state_mutex); }
        TaskHandle_t worker = nullptr;
        Status status{};
        struct Command {
            RadioOperation operation = RadioOperation::none;
            RadioConfig config{};
            detail::DataCommand data{};
            detail::InboxCommand inbox{};
            CompanionOperation companion = CompanionOperation::none;
            bool advert=false, flood=false;
#ifdef MESHCORE_VERIFY_LIVE_SYNC
            uint8_t live_sync_step=0;
            int64_t live_sync_due=0;
#endif
        };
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
        struct Runtime {
            RadioAdapter radio;
            RandomAdapter rng;
            mesh::LocalIdentity identity;
            storage::Store store;
            engine::NativeEngine engine{radio,rng,store};
            CompanionProtocol companion;
            detail::CommandQueue<Command, queue_capacity> commands;
        };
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
            if(status.state != State::ready || worker == nullptr){
                result = ESP_ERR_INVALID_STATE;
            }else if(!storage_snapshot.loaded && command.data.operation != DataOperation::reload &&
                     command.operation != RadioOperation::stop && command.companion != CompanionOperation::stop){
                result = ESP_ERR_INVALID_STATE;
            }else if(!runtime->commands.push(command)){
                result = ESP_ERR_NO_MEM;
            }else{
                ++status.commands_accepted;
                status.commands_pending = runtime->commands.size();
                target = worker;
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
        esp_err_t owner_advert(bool flood){
            const auto &s=runtime->store.settings();
            CompanionPosition pos{};
            if(s.share_position){
                if(s.gps_source){if(platform.position)pos=platform.position();}
                else pos={s.manual_position_valid,false,s.latitude_e6,s.longitude_e6,0};
            }
            const auto e=runtime->engine.advertise(flood,pos.valid,pos.latitude_e6,pos.longitude_e6);
            take_state();++status.advert_operation_revision;status.advert_operation_result=e;give_state();
            return e;
        }
        bool owner_advert_path(const uint8_t *key,AdvertPath &out){return runtime->engine.advert_path(key,out);}
        bool owner_pop_discovery(DiscoveryEvent &out){return runtime->engine.pop_discovery(out);}
        void owner_discard_discovery(){runtime->engine.discard_discovery();}
        esp_err_t owner_send_private(const uint8_t *prefix,uint32_t ts,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out){
            return runtime->engine.send_private(prefix,ts,attempt,text,len,session,out);
        }
        esp_err_t owner_send_channel(size_t index,uint32_t ts,const char *text,size_t len,uint32_t session){
            return runtime->engine.send_channel(index,ts,text,len,session);
        }
        bool owner_pop_confirmation(MessageConfirmation &out){return runtime->engine.pop_confirmation(out);}
        bool owner_next_sync(MessageSyncCandidate &out){return runtime->engine.next_companion_message(out);}
        bool owner_complete_sync(uint64_t id){
            take_state();const bool ok=runtime->engine.complete_companion_sync_locked(id);give_state();return ok;
        }
        void publish_storage_status(){
            take_state();
            copy_storage_status_locked();
            give_state();
        }
        bool same_radio(const RadioConfig &a,const RadioConfig &b){
            return a.frequency_hz==b.frequency_hz && a.bandwidth_hz==b.bandwidth_hz &&
                a.spreading_factor==b.spreading_factor && a.coding_rate==b.coding_rate && a.tx_power_dbm==b.tx_power_dbm;
        }
        void publish_companion_status(){
            auto copy=runtime->companion.status();copy.operation_revision=companion_revision;
            copy.last_operation=last_companion_operation;copy.operation_result=companion_result;
            take_state();companion_snapshot=copy;give_state();
        }
        esp_err_t activate_companion(CompanionOperation op){
            runtime->engine.discard_discovery();
            companion_result=op==CompanionOperation::start?runtime->companion.start(identity_snapshot,wake_owner):runtime->companion.stop();
            last_companion_operation=op;++companion_revision;return companion_result;
        }
        esp_err_t load_dataset(){
            if(runtime->store.status().loaded) return ESP_ERR_INVALID_STATE;
            const auto err=runtime->store.load(scheduler::now_us());
            if(err==ESP_OK){
                // Independent startup attempts: one peripheral failing must not
                // prevent the other from becoming operational.
                operation_result=runtime->radio.configure(runtime->store.settings().radio);
                if(operation_result==ESP_OK){
                    runtime->radio.setCADEnabled(runtime->store.settings().cad_enabled);
                    operation_result=runtime->radio.start();
                }
                last_operation=RadioOperation::start;++operation_revision;
                if(operation_result!=ESP_OK) ESP_LOGW(tag,"Automatic LoRa start failed: %s",esp_err_to_name(operation_result));
                runtime->engine.activate();
                publish_engine_status();
                log_memory("Before BLE");
                const auto ble_error=activate_companion(CompanionOperation::start);
                if(ble_error!=ESP_OK) ESP_LOGW(tag,"Automatic companion start failed: %s",esp_err_to_name(ble_error));
                log_memory("After BLE request");
            }
            return err;
        }
        esp_err_t dispatch_data(const detail::DataCommand &data){
            esp_err_t result=ESP_OK;
            // Potential I/O stays outside the snapshot lock. The data mutation
            // and its revision/result are published together under the lock.
            if(data.operation==DataOperation::reload){
                result=load_dataset();
            }else if(!runtime->store.status().loaded){
                result=ESP_ERR_INVALID_STATE;
            }else if(data.operation==DataOperation::settings){
                if(!storage::Store::valid_settings(data.settings)) result=ESP_ERR_INVALID_ARG;
                else if(runtime->engine.busy() && data.settings.airtime_factor_milli!=runtime->store.settings().airtime_factor_milli) result=ESP_ERR_INVALID_STATE;
                else if(!same_radio(runtime->store.settings().radio,data.settings.radio)) result=runtime->engine.busy()?ESP_ERR_INVALID_STATE:runtime->radio.configure(data.settings.radio);
                if(result==ESP_OK) runtime->radio.setCADEnabled(data.settings.cad_enabled);
            }
            const auto now=scheduler::now_us();
            take_state();
            if(result==ESP_OK){
                switch(data.operation){
                    case DataOperation::reload: break; // already loaded outside lock
                    case DataOperation::settings:
                        result=runtime->store.set_settings(data.settings,now);
                        if(result==ESP_OK)runtime->engine.set_retention_locked(runtime->store.settings().message_retention_seconds);
                        break;
                    case DataOperation::upsert_contact: result=runtime->store.upsert_contact(data.contact,now); break;
                    case DataOperation::delete_contact: result=runtime->store.delete_contact(data.contact.public_key,now); break;
                    case DataOperation::set_channel: result=runtime->store.set_channel(data.index,data.channel,now); break;
                    case DataOperation::delete_channel: result=runtime->store.delete_channel(data.index,now); break;
                    default: result=ESP_ERR_INVALID_ARG; break;
                }
            }
            data_result=result; last_data_operation=data.operation; ++data_revision;
            copy_storage_status_locked();
            give_state();return result;
        }
        esp_err_t owner_settings(const NodeSettings &s){detail::DataCommand d{};d.operation=DataOperation::settings;d.settings=s;return dispatch_data(d);}
        esp_err_t owner_upsert(const ContactRecord &c){detail::DataCommand d{};d.operation=DataOperation::upsert_contact;d.contact=c;return dispatch_data(d);}
        esp_err_t owner_delete(const uint8_t *key){detail::DataCommand d{};d.operation=DataOperation::delete_contact;std::memcpy(d.contact.public_key,key,32);return dispatch_data(d);}
        esp_err_t owner_channel(size_t i,const ChannelConfig &c){detail::DataCommand d{};d.operation=DataOperation::set_channel;d.index=i;d.channel=c;const auto err=dispatch_data(d);meshcore_port::crypto::wipe(&d.channel,sizeof(d.channel));return err;}
        esp_err_t owner_scope(const storage::ScopeConfig &scope){
            const auto now=scheduler::now_us();take_state();
            const auto err=runtime->store.set_scope(scope,now);
            data_result=err;last_data_operation=DataOperation::settings;++data_revision;
            copy_storage_status_locked();give_state();return err;
        }
        RadioStatus owner_radio_status(){return runtime->radio.status();}
        esp_err_t owner_delete_channel(size_t i){detail::DataCommand d{};d.operation=DataOperation::delete_channel;d.index=i;return dispatch_data(d);}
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
        void dispatch_inbox(const detail::InboxCommand &c){
            // Retention changes use the latest owner settings, not a stale UI copy.
            esp_err_t result=ESP_OK;
            if(c.operation==InboxOperation::set_retention){
                detail::DataCommand d{};d.operation=DataOperation::settings;d.settings=runtime->store.settings();
                d.settings.message_retention_seconds=c.seconds;result=dispatch_data(d);
            }
            take_state();
            switch(c.operation){
                case InboxOperation::mark_message_read:
                    if(!runtime->engine.mark_message_read(c.message_id))result=ESP_ERR_NOT_FOUND;
                    break;
                case InboxOperation::mark_conversation_read:
                    if(!runtime->engine.mark_conversation_read(c.conversation))result=ESP_ERR_NOT_FOUND;
                    break;
                case InboxOperation::reset_new_counter: runtime->engine.reset_new_message_counter();break;
                case InboxOperation::set_retention: break;
                default: result=ESP_ERR_INVALID_ARG;break;
            }
            last_inbox_operation=c.operation;inbox_operation_result=result;++inbox_operation_revision;
            give_state();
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
        void dispatch(const Command &command){
#ifdef MESHCORE_VERIFY_LIVE_SYNC
            if(command.live_sync_step){
                uint64_t id=0;const auto c=runtime->companion.status();
                // Recheck the requested phase in the owner. Never synthesize
                // an offline message after a reconnect already observed by BLE.
                const bool valid=command.live_sync_step==1?c.ready:!c.connected;
                const auto result=scheduler::now_us()>=command.live_sync_due?ESP_ERR_TIMEOUT:
                    valid?runtime->engine.inject_live_sync_test(command.live_sync_step,id):ESP_ERR_INVALID_STATE;
                take_state();++live_sync_snapshot.revision;live_sync_snapshot.step=command.live_sync_step;
                live_sync_snapshot.result=result;live_sync_snapshot.message_id=id;give_state();
                return;
            }
#endif
            if(command.inbox.operation!=InboxOperation::none){dispatch_inbox(command.inbox);return;}
            if(command.advert){(void)owner_advert(command.flood);return;}
            if(command.companion!=CompanionOperation::none){
                if(command.companion==CompanionOperation::start&&!runtime->store.status().loaded){
                    companion_result=ESP_ERR_INVALID_STATE;last_companion_operation=command.companion;++companion_revision;
                }else activate_companion(command.companion);
                return;
            }
            if(command.data.operation!=DataOperation::none){
                dispatch_data(command.data);
                return;
            }
            esp_err_t result = ESP_ERR_INVALID_ARG;
            // Preserve upstream Dispatcher ownership through a pending TX.
            // Caller may retry after engine pool is free; no raw completion path.
            if(runtime->engine.busy() && command.operation!=RadioOperation::none){
                ++operation_revision;last_operation=command.operation;operation_result=ESP_ERR_INVALID_STATE;return;
            }
            switch(command.operation){
                case RadioOperation::configure: {
                    if(!runtime->store.status().loaded){ result=ESP_ERR_INVALID_STATE; break; }
                    // Preserve explicit configure semantics even for the same profile.
                    result=runtime->radio.configure(command.config);
                    if(result==ESP_OK){
                        auto settings=runtime->store.settings(); settings.radio=command.config;
                        const auto now=scheduler::now_us();
                        take_state();
                        result=runtime->store.set_settings(settings,now);
                        copy_storage_status_locked();
                        give_state();
                    }
                    break;
                }
                case RadioOperation::start: result = runtime->store.status().loaded ? runtime->radio.start() : ESP_ERR_INVALID_STATE; break;
                case RadioOperation::stop: result = runtime->radio.stop(); break;
                case RadioOperation::restart: result = runtime->store.status().loaded ? runtime->radio.restart() : ESP_ERR_INVALID_STATE; break;
                case RadioOperation::none: break;
            }
            ++operation_revision;
            last_operation = command.operation;
            operation_result = result;
        }

        void worker_main(void *){
            startup::wait();
            take_state();
            status.state = State::initializing;
            give_state();
            // Seed before any RF/ADC consumer is active; use only the RAM DRBG afterward.
            runtime->rng.seed();
            IdentityInfo info{};
            const auto identity_error=storage::load_or_create_identity(runtime->identity,runtime->rng,info);
            take_state();
            identity_snapshot=info;
            give_state();
            if(identity_error!=ESP_OK){
                ESP_LOGE(tag,"Identity unavailable: %s; existing NVS retained",esp_err_to_name(identity_error));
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
            CompanionHost host{runtime->store,identity_snapshot,platform,owner_settings,owner_upsert,owner_delete,owner_channel,owner_delete_channel,owner_scope,owner_radio_status,owner_advert,owner_advert_path,owner_pop_discovery,owner_discard_discovery,owner_send_private,owner_send_channel,owner_pop_confirmation,owner_next_sync,owner_complete_sync};

            for(;;){
                for(size_t i = 0; i < command_budget; ++i){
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
                    give_state();
                    publish_radio_status();
                    publish_storage_status();
                    publish_companion_status();
                    maybe_publish_ready();
                    scheduler::wake(); // lifecycle completion; not per-packet data
                }
                // Dispatcher owns both RX and TX; never release its held packet
                // through the former raw-stage completion path.
                if(runtime->engine.initialized()) runtime->engine.service(scheduler::now_us());
                publish_engine_status();
                publish_radio_status();
                const bool ble_work=runtime->companion.service(host,scheduler::now_us());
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
