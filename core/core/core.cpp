#include "core.h"

#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace core {
    void init(){
        ESP_LOGI("core", "Foundation initialized");
    }

    void loop(){
        // Temporary foundation idle wait; replaced by event-driven waiting in milestone 2.
        vTaskDelay(1);
    }
}
