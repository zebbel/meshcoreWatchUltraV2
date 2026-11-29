#include "services.h"
#include "TimeService.h"
#include "esp_log.h"
namespace services {
    void init(){
        time_service::init();
        ESP_LOGI("services", "Foundation initialized");
    }
    void loop(){time_service::loop();}
}
