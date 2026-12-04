#include "EventBus.h"
#include "Scheduler.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include <array>
#include <atomic>
#include <type_traits>
#include <cstdlib>

namespace events {
    namespace {
        static_assert(std::is_trivially_copyable_v<Event>, "Events must be fixed-size value payloads");
        static_assert(sizeof(Event) <= 32, "Review RAM budget before adding larger payloads");
        static_assert(std::is_nothrow_copy_assignable_v<Event>);

        struct Slot {
            Subscription id = invalid_subscription;
            detail::Handler handler{};
        };

        // The lock protects only bounded memory operations, never callbacks or I/O.
        portMUX_TYPE queue_lock = portMUX_INITIALIZER_UNLOCKED;
        std::array<Event, queue_capacity> queue{};
        size_t head = 0;
        size_t tail = 0;
        Stats counters{};
        std::atomic<bool> ready{false};
        TaskHandle_t owner = nullptr;

        // Main-task-only registry. Mutation during dispatch is rejected.
        std::array<Slot, subscription_capacity> subscriptions{};
        Subscription next_id = 1;
        bool dispatching = false;

        bool is_owner(){
            return ready.load(std::memory_order_acquire) && xTaskGetCurrentTaskHandle() == owner;
        }

        bool pop(Event &event){
            portENTER_CRITICAL(&queue_lock);
            if(counters.pending == 0){
                portEXIT_CRITICAL(&queue_lock);
                return false;
            }
            event = queue[head];
            head = (head + 1) % queue_capacity;
            --counters.pending;
            portEXIT_CRITICAL(&queue_lock);
            return true;
        }

    }

    void init(){
        // Startup only, before any worker task is released.
        if(ready.load(std::memory_order_acquire)) return;
        owner = xTaskGetCurrentTaskHandle();
        if(owner == nullptr){
            ESP_LOGE("EventBus", "EventBus initialization failed");
            // trigger panic handler
            std::abort();
        }
        ready.store(true, std::memory_order_release);
        ESP_LOGI("EventBus", "EventBus ready (%u events, %u subscriptions)", static_cast<unsigned>(events::queue_capacity), static_cast<unsigned>(events::subscription_capacity));
    }

    bool publish(const Event &event){
        if(!ready.load(std::memory_order_acquire)) return false;
        portENTER_CRITICAL(&queue_lock);
        if(counters.pending == queue_capacity){
            ++counters.rejected_full;
            portEXIT_CRITICAL(&queue_lock);
            return false;
        }
        queue[tail] = event;
        tail = (tail + 1) % queue_capacity;
        ++counters.pending;
        ++counters.accepted;
        if(counters.pending > counters.high_watermark) counters.high_watermark = counters.pending;
        portEXIT_CRITICAL(&queue_lock);
        // Signal only after leaving the queue lock.
        scheduler::wake();
        return true;
    }

    Stats stats(){
        portENTER_CRITICAL(&queue_lock);
        const Stats snapshot = counters;
        portEXIT_CRITICAL(&queue_lock);
        return snapshot;
    }

    namespace detail {
        Subscription subscribe(Handler handler){
            if(!is_owner() || dispatching || next_id == invalid_subscription) return invalid_subscription;
            if(std::visit([](auto callback){ return callback == nullptr; }, handler)) return invalid_subscription;
            for(auto &slot : subscriptions){
                if(slot.id != invalid_subscription) continue;
                slot.handler = handler;
                slot.id = next_id++;
                return slot.id;
            }
            return invalid_subscription;
        }
    }

    bool unsubscribe(Subscription subscription){
        if(!is_owner() || dispatching || subscription == invalid_subscription) return false;
        for(auto &slot : subscriptions){
            if(slot.id != subscription) continue;
            slot.id = invalid_subscription;
            slot.handler = detail::Handler{};
            return true;
        }
        return false;
    }

    size_t loop(){
        if(!is_owner() || dispatching) return 0;
        dispatching = true;
        const size_t pending = stats().pending;
        const size_t limit = pending < dispatch_budget ? pending : dispatch_budget;
        size_t count = 0;
        Event event{};
        // Capture the initial depth so events published by handlers wait for a later pass.
        while(count < limit && pop(event)){
            std::visit([&event](const auto &payload){
                using T = std::decay_t<decltype(payload)>;
                for(const auto &slot : subscriptions){
                    if(slot.id == invalid_subscription) continue;
                    const auto observer = std::get_if<detail::Callback<Event>>(&slot.handler);
                    if(observer) { (*observer)(event); continue; }
                    const auto callback = std::get_if<detail::Callback<T>>(&slot.handler);
                    if(callback) (*callback)(payload);
                }
            }, event);
            ++count;
        }
        portENTER_CRITICAL(&queue_lock);
        counters.dispatched += count;
        portEXIT_CRITICAL(&queue_lock);
        dispatching = false;
        return count;
    }
}
