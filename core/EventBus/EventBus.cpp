#include "EventBus.h"
#include "Scheduler.h"
#ifdef MESHCORE_VERIFY_INTEGRATION
#include "EventBusVerification.h"
#endif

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
#ifdef MESHCORE_VERIFY_INTEGRATION
        // The real queue, but before any other layer subscribes or starts its
        // workers. Only our temporary callback can see these synthetic revisions.
        verification::StartupQueueResult startup_probe{};
        Subscription probe_subscription=invalid_subscription;
        unsigned seen=0;
        bool ordered=true, guarded=true, deferred=false;
        void probe_check(bool ok,const char *label){
            if(ok){++startup_probe.passed;ESP_LOGI("EVENTBUS_TEST","PASS: %s",label);}
            else{++startup_probe.failed;ESP_LOGE("EVENTBUS_TEST","FAIL: %s",label);}
        }
        void probe_callback(const MessageInboxChanged &e){
            if(seen<queue_capacity)ordered=ordered&&e.revision==seen;
            if(seen==0){
                guarded=loop()==0&&!unsubscribe(probe_subscription)&&subscribe(probe_callback)==invalid_subscription;
            }
            ++seen;
            if(e.revision==1000)deferred=publish(MessageInboxChanged{1001});
        }
        void verify_startup_queue(){
            bool isolated=stats().pending==0;
            for(const auto &slot:subscriptions)isolated=isolated&&slot.id==invalid_subscription;
            probe_subscription=isolated?subscribe(probe_callback):invalid_subscription;
            probe_check(isolated&&probe_subscription!=invalid_subscription,"isolated startup queue and temporary Main subscription");
            if(!isolated||probe_subscription==invalid_subscription)return;
            const auto before=stats();
            bool filled=true;
            for(uint32_t i=0;i<queue_capacity;++i)filled=publish(MessageInboxChanged{i})&&filled;
            const bool rejected=!publish(MessageInboxChanged{999});const auto full=stats();
            probe_check(filled&&rejected&&full.pending==queue_capacity&&full.accepted-before.accepted==queue_capacity&&full.rejected_full-before.rejected_full==1,"real EventBus saturates and reports one rejected edge");
            const auto first=loop();
            probe_check(first==dispatch_budget&&seen==dispatch_budget&&guarded&&stats().pending==queue_capacity-dispatch_budget,"dispatch budget and callback reentry/registry mutation guards");
            size_t drained=first;
            for(size_t i=0;i<queue_capacity;++i){if(!stats().pending)break;drained+=loop();}
            probe_check(drained==queue_capacity&&seen==queue_capacity&&ordered&&!stats().pending,"FIFO dispatch drains all retained events in bounded passes");
            const bool sent=publish(MessageInboxChanged{1000});const auto one=loop();
            const bool later=deferred&&one==1&&seen==queue_capacity+1&&stats().pending==1;
            const auto two=loop();
            probe_check(sent&&later&&two==1&&seen==queue_capacity+2&&!stats().pending,"callback publication waits for the next dispatch pass");
            const bool removed=unsubscribe(probe_subscription);const auto delivered=seen;
            const bool last=publish(MessageInboxChanged{1002});const auto final_count=loop();
            probe_check(removed&&!unsubscribe(probe_subscription)&&last&&final_count==1&&seen==delivered,"temporary subscription removed and normal queue still works");
            const auto after=stats();
            probe_check(!after.pending&&after.high_watermark==queue_capacity&&after.accepted-before.accepted==queue_capacity+3&&after.dispatched-before.dispatched==queue_capacity+3&&after.rejected_full-before.rejected_full==1,"all synthetic events drained; counters retain exact overflow evidence");
            // No synthetic event survives into normal layer startup, even on
            // assertion failure. At this point no other layer has a publisher.
            for(size_t i=0;i<queue_capacity&&stats().pending;++i)loop();
            // Fail closed on a broken dispatch implementation: at this point
            // all entries/subscriptions belong exclusively to this probe.
            if(stats().pending){
                portENTER_CRITICAL(&queue_lock);
                for(auto &entry:queue)entry=Event{};
                head=tail=0;counters.pending=0;
                portEXIT_CRITICAL(&queue_lock);
            }
            for(auto &slot:subscriptions)slot={};
        }
#endif

    }

    void init(){
        // Startup only, before any worker task is released.
        if(ready.load(std::memory_order_acquire)) return;
#ifdef MESHCORE_VERIFY_INTEGRATION
        probe_check(!publish(MessageInboxChanged{0})&&stats().pending==0,"publication before EventBus initialization rejected");
#endif
        owner = xTaskGetCurrentTaskHandle();
        if(owner == nullptr){
            ESP_LOGE("EventBus", "EventBus initialization failed");
            // trigger panic handler
            std::abort();
        }
        ready.store(true, std::memory_order_release);
        ESP_LOGI("EventBus", "EventBus ready (%u events, %u subscriptions)", static_cast<unsigned>(events::queue_capacity), static_cast<unsigned>(events::subscription_capacity));
#ifdef MESHCORE_VERIFY_INTEGRATION
        verify_startup_queue();
        ESP_LOGI("EVENTBUS_TEST","FINISHED passed=%u failed=%u expected=%u (before layer startup)",startup_probe.passed,startup_probe.failed,verification::expected);
#endif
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
            std::visit([](const auto &payload){
                using T = std::decay_t<decltype(payload)>;
                for(const auto &slot : subscriptions){
                    if(slot.id == invalid_subscription) continue;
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
#ifdef MESHCORE_VERIFY_INTEGRATION
    verification::StartupQueueResult verification::startup_queue_result(){return startup_probe;}
#endif
}
