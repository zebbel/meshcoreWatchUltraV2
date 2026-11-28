#include "hardware.h"
#include "System.h"
#include "NVS.h"

#include "esp_log.h"

namespace hardware {
    void init(){
        system::init();
        nvs::init();
        ESP_LOGI("hardware", "Foundation initialized");
    }

    void loop(){}
}
