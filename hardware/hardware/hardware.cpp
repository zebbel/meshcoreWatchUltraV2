#include "hardware.h"
#include "System.h"

#include "esp_log.h"

namespace hardware {
    void init(){
        system::init();
        ESP_LOGI("hardware", "Foundation initialized");
    }

    void loop(){}
}
