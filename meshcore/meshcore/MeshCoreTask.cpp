#include "MeshCoreTask.h"
#include "CommandQueue.h"
#include "RadioAdapter.h"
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
        struct Command { RadioOperation operation; RadioConfig config; };
        RadioStatus radio_snapshot{};
        RadioAdapter radio;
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
        void dispatch(const Command &command){
            esp_err_t result = ESP_ERR_INVALID_ARG;
            switch(command.operation){
                case RadioOperation::configure: result = radio.configure(command.config); break;
                case RadioOperation::start: result = radio.start(); break;
                case RadioOperation::stop: result = radio.stop(); break;
                case RadioOperation::restart: result = radio.restart(); break;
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
            // Future owner-context initialization belongs here, after the barrier.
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
            ESP_LOGI(tag, "Task ready (infrastructure only)");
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
                    portENTER_CRITICAL(&lock);
                    ++status.commands_processed;
                    portEXIT_CRITICAL(&lock);
                    publish_radio_status();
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
                const auto tx_deadline = radio.deadline_us();
                const int64_t deadline = tx_deadline >= 0 ? tx_deadline : no_deadline;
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
            return submit_command(Command{operation, config});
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
