#include "core.h"
#include "EventBus.h"
#include "Startup.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstdlib>

namespace core {
    void init(){
        startup::init();
        events::init();
    }

    void loop(){
        // Main reaches this point only after every layer init has returned.
        // startup is released and other tasks can start
        if(!startup::is_ready()){
            startup::release();
            ESP_LOGI("core", "Startup barrier released");
            // Informational only: readiness is persistent in Startup, not the queue.
            if(!events::publish(events::SystemReady{})){
                ESP_LOGW("core", "SystemReady notification not queued");
            }
        }

        // EventBus handling
        events::loop();

        // Temporary wait until the scheduler milestone defines notification ownership.
        vTaskDelay(1);
    }
}
