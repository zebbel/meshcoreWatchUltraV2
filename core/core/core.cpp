#include "core.h"
#include "EventBus.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstdlib>

namespace core {
    void init(){
        if(!events::init()){
            ESP_LOGE("core", "EventBus initialization failed");
            std::abort();
        }
        ESP_LOGI("core", "EventBus ready (%u events, %u subscriptions)", static_cast<unsigned>(events::queue_capacity), static_cast<unsigned>(events::subscription_capacity));
    }

    void loop(){
        events::loop();
        // Aggregate queue-full diagnostics at most once per second.
        static TickType_t last_report = 0;
        static uint64_t reported = 0;
        const TickType_t now = xTaskGetTickCount();
        if(now - last_report >= pdMS_TO_TICKS(1000)){
            last_report = now;
            const auto stats = events::stats();
            if(stats.rejected_full != reported){
                ESP_LOGW("core", "EventBus queue full: %llu rejected publications since last report", static_cast<unsigned long long>(stats.rejected_full - reported));
                reported = stats.rejected_full;
            }
        }
        // Temporary wait until the scheduler milestone defines notification ownership.
        vTaskDelay(1);
    }
}
