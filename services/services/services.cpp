#include "services.h"
#include "TimeService.h"
#include "MeshCoreApp.h"
#include "CompanionPlatformBridge.h"
#include "esp_log.h"

namespace services {
    void init(){
        time_service::init();
        const auto err=meshcore::configure_companion_platform(companion_platform::callbacks());
        if(err!=ESP_OK)ESP_LOGW("services","MeshCore platform binding unavailable: %s",esp_err_to_name(err));
        ESP_LOGI("services", "Foundation initialized");
    }
    void loop(){
        companion_platform::before_time_service();
        time_service::loop();
        companion_platform::after_time_service();
    }
}
