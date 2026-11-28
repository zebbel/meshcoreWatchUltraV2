#include "System.h"

#include "sdkconfig.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_pm.h"

#if !CONFIG_PM_ENABLE || !CONFIG_FREERTOS_USE_TICKLESS_IDLE || !CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION
#error "Enable PM, FreeRTOS tickless idle and USB Serial/JTAG automatic light-sleep protection in sdkconfig (see docs/DEVELOPMENT.md)."
#endif

namespace hardware::system {
    void init(){
        // CPU throtteling and light sleep
        // Suppress unnecessary ESP-IDF sleep information.
        esp_log_level_set("sleep", ESP_LOG_WARN);
        
        esp_pm_config_t config{};
        config.max_freq_mhz = 160;
        config.min_freq_mhz = 80;
        config.light_sleep_enable = true;
        ESP_ERROR_CHECK(esp_pm_configure(&config));
        ESP_LOGI("System", "Power management configured: 80-160 MHz, automatic light sleep enabled, USB protection enabled");
    }
}
