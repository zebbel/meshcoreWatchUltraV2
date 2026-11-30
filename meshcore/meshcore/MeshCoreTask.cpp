#include "MeshCoreTask.h"
#include "CommandQueue.h"
#include "RadioAdapter.h"
#include "RandomAdapter.h"
#include "MeshIdentityStore.h"
#include "MeshCoreStorage.h"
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
        portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
        TaskHandle_t worker = nullptr;
        Status status{};
        struct Command {
            RadioOperation operation = RadioOperation::none;
            RadioConfig config{};
            detail::DataCommand data{};
        };
        RadioStatus radio_snapshot{};
        RadioAdapter radio;
        RandomAdapter rng;
        mesh::LocalIdentity identity;
        IdentityInfo identity_snapshot{};
        storage::Store store;
        StorageStatus storage_snapshot{};
        uint32_t data_revision = 0;
        DataOperation last_data_operation = DataOperation::none;
        esp_err_t data_result = ESP_OK;
        uint32_t operation_revision = 0;
        RadioOperation last_operation = RadioOperation::none;
        esp_err_t operation_result = ESP_OK;
        detail::CommandQueue<Command, queue_capacity> commands;

        esp_err_t submit_command(const Command &command){
            TaskHandle_t target = nullptr;
            esp_err_t result = ESP_OK;
            portENTER_CRITICAL(&lock);
            if(status.state != State::ready || worker == nullptr){
                result = ESP_ERR_INVALID_STATE;
            }else if(!storage_snapshot.loaded && command.data.operation != DataOperation::reload &&
                     command.operation != RadioOperation::stop){
                result = ESP_ERR_INVALID_STATE;
            }else if(!commands.push(command)){
                result = ESP_ERR_NO_MEM;
            }else{
                ++status.commands_accepted;
                status.commands_pending = commands.size();
                target = worker;
            }
            if(result != ESP_OK) ++status.commands_rejected;
            portEXIT_CRITICAL(&lock);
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
            auto copy = radio.status();
            copy.operation_revision = operation_revision;
            copy.last_operation = last_operation;
            copy.operation_result = operation_result;
            portENTER_CRITICAL(&lock);
            radio_snapshot = copy;
            portEXIT_CRITICAL(&lock);
        }
        void copy_storage_status_locked(){
            storage_snapshot=store.status();
            storage_snapshot.operation_revision=data_revision;
            storage_snapshot.last_operation=last_data_operation;
            storage_snapshot.operation_result=data_result;
        }
        void publish_storage_status(){
            portENTER_CRITICAL(&lock);
            copy_storage_status_locked();
            portEXIT_CRITICAL(&lock);
        }
        bool same_radio(const RadioConfig &a,const RadioConfig &b){
            return a.frequency_hz==b.frequency_hz && a.bandwidth_hz==b.bandwidth_hz &&
                a.spreading_factor==b.spreading_factor && a.coding_rate==b.coding_rate && a.tx_power_dbm==b.tx_power_dbm;
        }
        esp_err_t load_dataset(){
            if(store.status().loaded) return ESP_ERR_INVALID_STATE;
            const auto err=store.load(scheduler::now_us());
            if(err==ESP_OK){
                // Select persisted config but leave SX1262 powered OFF.
                const auto configured=radio.configure(store.settings().radio);
                if(configured!=ESP_OK) return configured;
                radio.setCADEnabled(store.settings().cad_enabled);
            }
            return err;
        }
        void dispatch_data(const detail::DataCommand &data){
            esp_err_t result=ESP_OK;
            // Potential I/O stays outside the snapshot lock. The data mutation
            // and its revision/result are published together under the lock.
            if(data.operation==DataOperation::reload){
                result=load_dataset();
            }else if(!store.status().loaded){
                result=ESP_ERR_INVALID_STATE;
            }else if(data.operation==DataOperation::settings){
                if(!storage::Store::valid_settings(data.settings)) result=ESP_ERR_INVALID_ARG;
                else if(!same_radio(store.settings().radio,data.settings.radio)) result=radio.configure(data.settings.radio);
                if(result==ESP_OK) radio.setCADEnabled(data.settings.cad_enabled);
            }
            const auto now=scheduler::now_us();
            portENTER_CRITICAL(&lock);
            if(result==ESP_OK){
                switch(data.operation){
                    case DataOperation::reload: break; // already loaded outside lock
                    case DataOperation::settings: result=store.set_settings(data.settings,now); break;
                    case DataOperation::upsert_contact: result=store.upsert_contact(data.contact,now); break;
                    case DataOperation::delete_contact: result=store.delete_contact(data.contact.public_key,now); break;
                    case DataOperation::set_channel: result=store.set_channel(data.index,data.channel,now); break;
                    case DataOperation::delete_channel: result=store.delete_channel(data.index,now); break;
                    default: result=ESP_ERR_INVALID_ARG; break;
                }
            }
            data_result=result; last_data_operation=data.operation; ++data_revision;
            copy_storage_status_locked();
            portEXIT_CRITICAL(&lock);
        }
        void dispatch(const Command &command){
            if(command.data.operation!=DataOperation::none){
                dispatch_data(command.data);
                return;
            }
            esp_err_t result = ESP_ERR_INVALID_ARG;
            switch(command.operation){
                case RadioOperation::configure: {
                    if(!store.status().loaded){ result=ESP_ERR_INVALID_STATE; break; }
                    // Preserve explicit configure semantics even for the same profile.
                    result=radio.configure(command.config);
                    if(result==ESP_OK){
                        auto settings=store.settings(); settings.radio=command.config;
                        const auto now=scheduler::now_us();
                        portENTER_CRITICAL(&lock);
                        result=store.set_settings(settings,now);
                        copy_storage_status_locked();
                        portEXIT_CRITICAL(&lock);
                    }
                    break;
                }
                case RadioOperation::start: result = store.status().loaded ? radio.start() : ESP_ERR_INVALID_STATE; break;
                case RadioOperation::stop: result = radio.stop(); break;
                case RadioOperation::restart: result = store.status().loaded ? radio.restart() : ESP_ERR_INVALID_STATE; break;
                case RadioOperation::none: break;
            }
            ++operation_revision;
            last_operation = command.operation;
            operation_result = result;
        }

        void worker_main(void *){
            startup::wait();
            portENTER_CRITICAL(&lock);
            status.state = State::initializing;
            portEXIT_CRITICAL(&lock);
            // No Wi-Fi/BLE/ADC consumer is active during 4.4 startup. Seed once,
            // then use only the RAM DRBG; preserve startup ordering in 4.6.
            rng.seed();
            IdentityInfo info{};
            const auto identity_error=storage::load_or_create_identity(identity,rng,info);
            portENTER_CRITICAL(&lock);
            identity_snapshot=info;
            portEXIT_CRITICAL(&lock);
            if(identity_error!=ESP_OK){
                ESP_LOGE(tag,"Identity unavailable: %s; existing NVS retained",esp_err_to_name(identity_error));
                const auto watermark=uxTaskGetStackHighWaterMark(nullptr);
                portENTER_CRITICAL(&lock);
                status.state=State::fault; status.last_error=identity_error;
                status.stack_high_watermark_bytes=watermark;
                portEXIT_CRITICAL(&lock);
                scheduler::wake();
                for(;;) ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            }
            ESP_LOGI(tag,"Identity %s (NVS)",info.created_on_boot?"created":"loaded");
            const auto storage_error=load_dataset();
            publish_storage_status();
            publish_radio_status();
            if(storage_error!=ESP_OK) ESP_LOGW(tag,"SD unavailable; radio inactive until successful reload");
            const auto watermark = uxTaskGetStackHighWaterMark(nullptr);
            portENTER_CRITICAL(&lock);
            status.state = State::ready;
            status.stack_high_watermark_bytes = watermark;
            portEXIT_CRITICAL(&lock);
            const bool queued = events::publish(events::MeshCoreReady{});
            portENTER_CRITICAL(&lock);
            status.ready_event_queued = queued;
            portEXIT_CRITICAL(&lock);
            if(!queued) ESP_LOGW(tag, "MeshCoreReady notification not queued");
            ESP_LOGI(tag, "Task ready (identity valid, SD loaded=%u; radio off)", unsigned(store.status().loaded));
            scheduler::wake(); // readiness remains visible even if EventBus was full

            for(;;){
                for(size_t i = 0; i < command_budget; ++i){
                    Command command{};
                    portENTER_CRITICAL(&lock);
                    const bool available = commands.pop(command);
                    status.commands_pending = commands.size();
                    portEXIT_CRITICAL(&lock);
                    if(!available) break;
                    dispatch(command);
                    meshcore_port::crypto::wipe(&command.data, sizeof(command.data));
                    portENTER_CRITICAL(&lock);
                    ++status.commands_processed;
                    portEXIT_CRITICAL(&lock);
                    publish_radio_status();
                    publish_storage_status();
                    scheduler::wake(); // lifecycle completion; not per-packet data
                }
                // Raw stage: drain a bounded number of frames. 4.5 replaces
                // this drain with the upstream engine (which calls recvRaw).
                radio.loop();
                if(radio.tx_terminal()){
                    (void)radio.isSendComplete(); // never equate terminal failure with success
                    radio.onSendFinished();
                }
                uint8_t raw[MAX_TRANS_UNIT]{};
                for(size_t i = 0; i < 4 && radio.isInRecvMode() && radio.irq_pending(); ++i){
                    (void)radio.recvRaw(raw, sizeof(raw));
                }
                publish_radio_status();
                // Avoid blocking on SD while TX or a pending RX needs the owner.
                // Storage deadlines are absolute; no clean-data polling.
                const auto now=scheduler::now_us();
                auto sd_deadline=store.deadline_us();
                if(sd_deadline>=0 && now>=sd_deadline && !radio.irq_pending() && radio.deadline_us()<0){
                    store.service(now);
                    publish_storage_status();
                    scheduler::wake();
                    sd_deadline=store.deadline_us();
                }
                const auto tx_deadline = radio.deadline_us();
                int64_t deadline = tx_deadline >= 0 ? tx_deadline : no_deadline;
                // A due storage write during TX waits on TX IRQ/driver deadline,
                // not a one-tick spin. Future writes are considered normally.
                if(sd_deadline>=0 && !(tx_deadline>=0 && sd_deadline<=scheduler::now_us())) deadline=std::min(deadline,sd_deadline);
                const auto free_stack = uxTaskGetStackHighWaterMark(nullptr);
                portENTER_CRITICAL(&lock);
                status.stack_high_watermark_bytes = free_stack;
                const bool pending = commands.size() != 0;
                portEXIT_CRITICAL(&lock);
                if(pending || radio.irq_pending()){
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
        void init_task(){
            portENTER_CRITICAL(&lock);
            if(status.state != State::off){
                portEXIT_CRITICAL(&lock);
                return;
            }
            status.state = State::waiting_for_startup;
            portEXIT_CRITICAL(&lock);
            const auto created = xTaskCreateStatic(worker_main, "MeshCore", stack_bytes, nullptr, priority, stack_storage, &task_storage);
            portENTER_CRITICAL(&lock);
            worker = created;
            if(created == nullptr){
                status.state = State::fault;
                status.last_error = ESP_ERR_NO_MEM;
            }
            portEXIT_CRITICAL(&lock);
            if(created == nullptr) ESP_LOGE(tag, "Task creation failed; MeshCore disabled");
            else ESP_LOGI(tag, "Task created (unpinned, stack=%u bytes, priority=%u)", static_cast<unsigned>(stack_bytes), static_cast<unsigned>(priority));
        }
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
        IdentityInfo identity_info(){
            portENTER_CRITICAL(&lock); const auto copy=identity_snapshot; portEXIT_CRITICAL(&lock); return copy;
        }
        StorageStatus storage_status(){
            portENTER_CRITICAL(&lock); const auto copy=storage_snapshot; portEXIT_CRITICAL(&lock); return copy;
        }
        bool settings_snapshot(NodeSettings &out){
            portENTER_CRITICAL(&lock);
            const bool valid=storage_snapshot.loaded;
            if(valid) out=store.settings();
            portEXIT_CRITICAL(&lock); return valid;
        }
        bool contact_snapshot(size_t index,uint32_t revision,ContactRecord &out){
            portENTER_CRITICAL(&lock);
            const bool valid=storage_snapshot.loaded && storage_snapshot.contact_revision==revision && store.contact_at(index,out);
            portEXIT_CRITICAL(&lock); return valid;
        }
        bool channel_snapshot(size_t index,uint32_t revision,ChannelInfo &out){
            portENTER_CRITICAL(&lock);
            const bool valid=storage_snapshot.loaded && storage_snapshot.channel_revision==revision && store.channel_info(index,out);
            portEXIT_CRITICAL(&lock); return valid;
        }
        RadioStatus radio_status(){
            portENTER_CRITICAL(&lock);
            const RadioStatus copy = radio_snapshot;
            portEXIT_CRITICAL(&lock);
            return copy;
        }
        Status task_status(){
            portENTER_CRITICAL(&lock);
            const Status copy = status;
            portEXIT_CRITICAL(&lock);
            return copy;
        }
    }
}
