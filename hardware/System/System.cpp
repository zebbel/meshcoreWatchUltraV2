#include "System.h"

#include "sdkconfig.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_pm.h"

#if !CONFIG_PM_ENABLE || !CONFIG_FREERTOS_USE_TICKLESS_IDLE || !CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION
#error "Enable PM, FreeRTOS tickless idle and USB Serial/JTAG automatic light-sleep protection in sdkconfig (see docs/DEVELOPMENT.md)."
#endif

namespace hardware::system {
    namespace {
        // Main-owned, permanent handle. Hold only while external power is possible
        // or the PMU has not provided a valid power sample.
        esp_pm_lock_handle_t usb_sleep_lock = nullptr;
        bool usb_sleep_locked = false;
        // Stage 8.10 A/B setting: global DFS ceiling, not a UI-only clock.
        constexpr int max_cpu_mhz = 240;
    }

    void init(){
        // Protect boot before automatic light sleep is enabled. The hardware
        // coordinator supplies the initial PMU sample after AXP2101 init.
        ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "usb_vbus", &usb_sleep_lock));
        ESP_ERROR_CHECK(esp_pm_lock_acquire(usb_sleep_lock));
        usb_sleep_locked = true;
        // CPU frequency scaling and automatic light sleep
        // Suppress unnecessary ESP-IDF sleep information.
        esp_log_level_set("sleep", ESP_LOG_WARN);

        esp_pm_config_t config{};
        config.max_freq_mhz = max_cpu_mhz;
        config.min_freq_mhz = 80;
        config.light_sleep_enable = true;
        ESP_ERROR_CHECK(esp_pm_configure(&config));
        ESP_LOGI("System", "Power management configured: 80-%d MHz, automatic light sleep enabled, USB protection enabled; VBUS guard held pending PMU sample", max_cpu_mhz);
    }

    void update_usb_power(bool valid, bool connected){
        // An unknown sample is not evidence that USB was removed. Fail closed
        // until a valid battery-only sample arrives. Idempotent across passes.
        const bool hold = !valid || connected;
        if(hold == usb_sleep_locked) return;
        if(hold){
            ESP_ERROR_CHECK(esp_pm_lock_acquire(usb_sleep_lock));
            usb_sleep_locked = true;
            ESP_LOGI("System", "VBUS sleep guard acquired (%s)", valid ? "external power possible" : "PMU state unknown");
        }else{
            ESP_ERROR_CHECK(esp_pm_lock_release(usb_sleep_lock));
            usb_sleep_locked = false;
            ESP_LOGI("System", "VBUS sleep guard released (battery operation)");
        }
    }
}
