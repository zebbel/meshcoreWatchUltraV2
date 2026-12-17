#include "System.h"

#include "sdkconfig.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "PowerLockDiagnostics.h"
#include "esp_freertos_hooks.h"
#include "driver/usb_serial_jtag.h"
#include "Scheduler.h"
#include <atomic>

#if !CONFIG_PM_ENABLE || !CONFIG_FREERTOS_USE_TICKLESS_IDLE || !CONFIG_USJ_NO_AUTO_LS_ON_CONNECTION
#error "Enable PM, FreeRTOS tickless idle and USB Serial/JTAG automatic light-sleep protection in sdkconfig (see docs/DEVELOPMENT.md)."
#endif

// Only the callback facility is required. The collector registers at runtime.
#if !CONFIG_PM_LIGHT_SLEEP_CALLBACKS || CONFIG_ESP_TIMER_PROFILING
#error "Enable PM_LIGHT_SLEEP_CALLBACKS and leave ESP_TIMER_PROFILING off; reconfigure."
#endif
#if (defined(CONFIG_PM_PROFILING) && CONFIG_PM_PROFILING) != (defined(CONFIG_MESHCORE_SLEEP_DIAGNOSTICS_EXTENDED) && CONFIG_MESHCORE_SLEEP_DIAGNOSTICS_EXTENDED)
#error "PM_PROFILING must match MESHCORE_SLEEP_DIAGNOSTICS_EXTENDED; reconfigure."
#endif
#if CONFIG_FREERTOS_HZ != 100 || CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP != 2
#error "Production power policy requires CONFIG_FREERTOS_HZ=100 and CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP=2."
#endif
#if !CONFIG_PM_SLP_IRAM_OPT || !CONFIG_PM_RTOS_IDLE_OPT || !CONFIG_ESP_TIMER_IN_IRAM
#error "Production power policy requires the Stage 9.4 SDK IRAM fast path; see docs/hardware/System.md."
#endif

namespace hardware::system {
    namespace {
        // Main-owned, permanent handle. Hold only while external power is possible
        // or the PMU has not provided a valid power sample.
        esp_pm_lock_handle_t usb_sleep_lock = nullptr;
        bool usb_sleep_locked = false;
        // Global DFS ceiling, not a UI-only clock.
        constexpr int max_cpu_mhz = 240;
        // CPU0 runs the SDK SOF tick monitor. Observe its cached status in
        // task-context idle hook (getter is not documented IRAM-safe).
        // No timer, polling task, I2C, log, or ISR calls here. Returning true
        // permits the existing idle/sleep path. Only an edge signals Main.
        bool idle_usb_host = false; // CPU0 idle hook only after registration.
        bool main_usb_host = false; // Main only.
        std::atomic<bool> usb_change_pending{false};
        bool usb_idle_hook(){
            const bool connected = usb_serial_jtag_is_connected();
            if(connected != idle_usb_host){
                idle_usb_host = connected;
                usb_change_pending.store(true, std::memory_order_release);
                scheduler::wake();
            }
            return true;
        }
    }

    void init(){
        // Protect boot before automatic light sleep is enabled. The hardware
        // coordinator supplies the initial PMU sample after AXP2101 init.
        ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "usb_vbus", &usb_sleep_lock));
        ESP_ERROR_CHECK(power_lock_diagnostics::acquire(usb_sleep_lock, power_lock_diagnostics::Id::usb_vbus));
        usb_sleep_locked = true;
        // CPU frequency scaling and automatic light sleep
        // Suppress unnecessary ESP-IDF sleep information.
        esp_log_level_set("sleep", ESP_LOG_WARN);

        esp_pm_config_t config{};
        config.max_freq_mhz = max_cpu_mhz;
        config.min_freq_mhz = 80;
        config.light_sleep_enable = true;
        ESP_ERROR_CHECK(esp_pm_configure(&config));
        main_usb_host = idle_usb_host = usb_serial_jtag_is_connected();
        const auto hook_error = esp_register_freertos_idle_hook_for_cpu(usb_idle_hook, 0);
        if(hook_error != ESP_OK) ESP_LOGW("System", "USB host idle hook unavailable: %s; PMU IRQ and ordinary samples remain", esp_err_to_name(hook_error));
        else ESP_LOGI("System", "USB host edge monitor ready (CPU0 idle hook)");
        ESP_LOGI("System", "Power management configured: 80-%d MHz, automatic light sleep enabled, USB protection enabled; VBUS guard held pending PMU sample", max_cpu_mhz);
        ESP_LOGI("System", "Production PM: 100 Hz, 20 ms idle threshold, SDK IRAM fast path enabled, SDK lock profiling=%s",
#if CONFIG_PM_PROFILING
            "enabled"
#else
            "disabled"
#endif
        );
    }

    bool usb_host_connected(){ return main_usb_host; }

    bool consume_usb_host_change(bool &connected){
        // Consume before reading to retain a racing producer's next edge.
        const bool pending = usb_change_pending.exchange(false, std::memory_order_acq_rel);
        connected = usb_serial_jtag_is_connected();
        const bool changed = connected != main_usb_host;
        main_usb_host = connected;
        return pending || changed;
    }

    void update_usb_power(bool valid, bool connected){
        // An unknown sample is not evidence that USB was removed. Fail closed
        // until a valid battery-only sample arrives. Idempotent across passes.
        const bool hold = !valid || connected;
        if(hold == usb_sleep_locked) return;
        if(hold){
            ESP_ERROR_CHECK(power_lock_diagnostics::acquire(usb_sleep_lock, power_lock_diagnostics::Id::usb_vbus));
            usb_sleep_locked = true;
            ESP_LOGI("System", "VBUS sleep guard acquired (%s)", valid ? "external power possible" : "PMU state unknown");
        }else{
            ESP_ERROR_CHECK(power_lock_diagnostics::release(usb_sleep_lock, power_lock_diagnostics::Id::usb_vbus));
            usb_sleep_locked = false;
            ESP_LOGI("System", "VBUS sleep guard released (battery operation)");
        }
    }
}
