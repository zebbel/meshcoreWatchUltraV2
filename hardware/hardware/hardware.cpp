#include "hardware.h"
#include "System.h"
#include "NVS.h"
#include "Board.h"

#include "esp_log.h"

namespace hardware {
    void init(){
        system::init();
        nvs::init();
        board::init();
        ESP_LOGI("hardware", "Foundation initialized");
    }

    void loop(){}
}
