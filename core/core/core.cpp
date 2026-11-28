#include "core.h"
#include "EventBus.h"
#include "Startup.h"
#include "Scheduler.h"

#include "esp_log.h"

namespace core {
    void init(){
        startup::init();
        scheduler::init();
        events::init();
    }

    void loop(){
        // Main reaches this point only after every layer init has returned.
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

        // Wait for new work or the earliest requested deadline.
        scheduler::wait(events::stats().pending != 0);
    }
}
