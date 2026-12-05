#include "Scheduler.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include <atomic>
#include <cstdlib>
#include <limits>

namespace scheduler {
    namespace {
        constexpr int64_t no_deadline = std::numeric_limits<int64_t>::max();
        constexpr uint64_t us_per_second = 1000000;
        StaticSemaphore_t storage{};
        std::atomic<SemaphoreHandle_t> signal{nullptr};
        TaskHandle_t owner = nullptr;
        int64_t next_deadline = no_deadline;
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
        WakeDiagnostics main_stats{};
        // Only wake request counters are shared. Never call RTOS/PM APIs
        // while holding this diagnostic lock; use the existing ISR primitive.
        portMUX_TYPE stats_lock = portMUX_INITIALIZER_UNLOCKED;
        void take_signal(SemaphoreHandle_t handle, TickType_t ticks){
            if(xSemaphoreTake(handle, ticks) == pdTRUE) ++main_stats.signaled;
            else ++main_stats.timed_out;
        }
#else
        void take_signal(SemaphoreHandle_t handle, TickType_t ticks){
            xSemaphoreTake(handle, ticks);
        }
#endif

        SemaphoreHandle_t owner_signal(){
            const auto handle = signal.load(std::memory_order_acquire);
            if(handle == nullptr || xTaskGetCurrentTaskHandle() != owner) std::abort();
            return handle;
        }

        TickType_t deadline_ticks(uint64_t remaining_us){
            // Round up; reserve portMAX_DELAY for an indefinite wait.
            const uint64_t max_ticks = static_cast<uint64_t>(portMAX_DELAY) - 1;
            const uint64_t rate = configTICK_RATE_HZ;
            const uint64_t seconds = remaining_us / us_per_second;
            if(seconds > max_ticks / rate) return static_cast<TickType_t>(max_ticks);
            const uint64_t ticks = seconds * rate + ((remaining_us % us_per_second) * rate + us_per_second - 1) / us_per_second;
            return static_cast<TickType_t>(ticks > max_ticks ? max_ticks : ticks);
        }
    }

    void init(){
        if(signal.load(std::memory_order_acquire) != nullptr) std::abort();
        owner = xTaskGetCurrentTaskHandle();
        const auto handle = xSemaphoreCreateBinaryStatic(&storage);
        if(owner == nullptr || handle == nullptr){
            ESP_LOGE("Scheduler", "Initialization failed");
            std::abort();
        }
        signal.store(handle, std::memory_order_release);
    }

    int64_t now_us(){
        return esp_timer_get_time();
    }

    void request_deadline(int64_t deadline_us){
        owner_signal();
        if(deadline_us < 0 || deadline_us == no_deadline) std::abort();
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
        ++main_stats.deadline_requests;
#endif
        if(deadline_us < next_deadline) next_deadline = deadline_us;
    }

    void wake(){
        const auto handle = signal.load(std::memory_order_acquire);
        if(handle == nullptr) std::abort();
        // A full binary semaphore already holds a pending wake request.
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
        const auto result = xSemaphoreGive(handle);
        portENTER_CRITICAL(&stats_lock);
        ++main_stats.task_wakes;
        if(result != pdTRUE) ++main_stats.task_coalesced;
        portEXIT_CRITICAL(&stats_lock);
#else
        xSemaphoreGive(handle);
#endif
    }

    void wake_from_isr(){
        const auto handle = signal.load(std::memory_order_acquire);
        if(handle == nullptr) return;
        BaseType_t higher_priority_task_woken = pdFALSE;
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
        const auto result = xSemaphoreGiveFromISR(handle, &higher_priority_task_woken);
        portENTER_CRITICAL_ISR(&stats_lock);
        ++main_stats.isr_wakes;
        if(result != pdTRUE) ++main_stats.isr_coalesced;
        portEXIT_CRITICAL_ISR(&stats_lock);
#else
        xSemaphoreGiveFromISR(handle, &higher_priority_task_woken);
#endif
        if(higher_priority_task_woken == pdTRUE) portYIELD_FROM_ISR();
    }

    WakeDiagnostics get_diagnostics(){
        owner_signal();
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
        portENTER_CRITICAL(&stats_lock);
        const auto result = main_stats;
        portEXIT_CRITICAL(&stats_lock);
        return result;
#else
        return {};
#endif
    }

    void wait(bool work_pending){
        const auto handle = owner_signal();
        const int64_t deadline = next_deadline;
        // Each layer reports its current deadline again on the next pass.
        next_deadline = no_deadline;
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
        ++main_stats.passes;
#endif
        if(work_pending || (deadline != no_deadline && deadline <= now_us())){
            // Preserve CPU fairness during sustained immediately due work.
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
            if(work_pending) ++main_stats.pending_work;
            else ++main_stats.due_deadline;
#endif
            vTaskDelay(1);
            return;
        }
        if(deadline == no_deadline){
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
            ++main_stats.indefinite_waits;
#endif
            take_signal(handle, portMAX_DELAY);
            return;
        }
        const int64_t remaining_us = deadline - now_us();
        if(remaining_us <= 0){
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
            ++main_stats.late_deadline;
#endif
            return;
        }
        // The retained token also covers a wake arriving before this wait.
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
        ++main_stats.timed_waits;
#endif
        take_signal(handle, deadline_ticks(static_cast<uint64_t>(remaining_us)));
    }
}
