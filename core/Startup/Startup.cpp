#include "Startup.h"

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include <atomic>
#include <cstdlib>

namespace startup {
    namespace {
        constexpr EventBits_t ready_bit = 1U;
        StaticEventGroup_t storage{};
        std::atomic<EventGroupHandle_t> group{nullptr};
        TaskHandle_t owner = nullptr;
    }

    void init(){
        // Startup-only: Main initializes before creating any worker tasks.
        if(group.load(std::memory_order_acquire) != nullptr) std::abort();
        owner = xTaskGetCurrentTaskHandle();
        const auto handle = xEventGroupCreateStatic(&storage);
        if(owner == nullptr || handle == nullptr) std::abort();
        group.store(handle, std::memory_order_release);
    }

    void wait(){
        const auto handle = group.load(std::memory_order_acquire);
        if(handle == nullptr) std::abort();
        // Main must never block waiting for its own release operation.
        if(xTaskGetCurrentTaskHandle() == owner && !is_ready()) std::abort();
        // Never clear the bit: all current and future workers see readiness.
        while((xEventGroupWaitBits(handle, ready_bit, pdFALSE, pdTRUE, portMAX_DELAY) & ready_bit) == 0){}
    }

    void release(){
        const auto handle = group.load(std::memory_order_acquire);
        if(handle == nullptr || xTaskGetCurrentTaskHandle() != owner) std::abort();
        xEventGroupSetBits(handle, ready_bit);
    }

    bool is_ready(){
        const auto handle = group.load(std::memory_order_acquire);
        return handle != nullptr && (xEventGroupGetBits(handle) & ready_bit) != 0;
    }
}
