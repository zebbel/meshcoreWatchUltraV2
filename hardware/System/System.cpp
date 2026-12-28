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
#if !CONFIG_PM_LIGHT_SLEEP_CALLBACKS || CONFIG_PM_PROFILING || CONFIG_ESP_TIMER_PROFILING
#error "Enable PM_LIGHT_SLEEP_CALLBACKS and leave PM_PROFILING and ESP_TIMER_PROFILING off; reconfigure."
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
        bool pmu_requires_guard = true, storage_requires_guard = false;
        std::atomic<bool> storage_mode{false};
        std::atomic<bool> storage_host{false};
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
            if(storage_mode.load(std::memory_order_acquire)) return true;
            const bool connected = usb_serial_jtag_is_connected();
            if(connected != idle_usb_host){
                idle_usb_host = connected;
                if(!storage_mode.load(std::memory_order_acquire)){
                    usb_change_pending.store(true, std::memory_order_release);
                    scheduler::wake();
                }
            }
            return true;
        }
        void apply_usb_guard(){
            const bool hold = pmu_requires_guard || storage_requires_guard || storage_mode.load(std::memory_order_acquire);
            if(hold == usb_sleep_locked) return;
            if(hold) ESP_ERROR_CHECK(power_lock_diagnostics::acquire(usb_sleep_lock, power_lock_diagnostics::Id::usb_vbus));
            else ESP_ERROR_CHECK(power_lock_diagnostics::release(usb_sleep_lock, power_lock_diagnostics::Id::usb_vbus));
            usb_sleep_locked = hold;
            ESP_LOGI("System", "USB sleep guard %s", hold ? "acquired" : "released");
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
        ESP_LOGI("System", "Production PM: 100 Hz, 20 ms idle threshold, SDK IRAM fast path enabled, SDK lock profiling=disabled");
    }

    bool usb_host_connected(){ return main_usb_host; }

    bool consume_usb_host_change(bool &connected){
        // Consume before reading to retain a racing producer's next edge.
        const bool pending = usb_change_pending.exchange(false, std::memory_order_acq_rel);
        connected = storage_mode.load(std::memory_order_acquire) ? storage_host.load(std::memory_order_acquire) : usb_serial_jtag_is_connected();
        const bool changed = connected != main_usb_host;
        main_usb_host = connected;
        return pending || changed;
    }

    void update_usb_power(bool valid, bool connected){
        pmu_requires_guard = !valid || connected;
        apply_usb_guard();
    }

    void set_usb_storage_guard(bool enabled){
        storage_requires_guard = enabled;
        apply_usb_guard();
    }

    void set_usb_storage_mode(bool enabled){
        if(enabled == storage_mode.load(std::memory_order_acquire)) return;
        if(enabled) storage_host.store(main_usb_host, std::memory_order_release);
        storage_mode.store(enabled, std::memory_order_release);
        apply_usb_guard();
        usb_change_pending.store(true, std::memory_order_release);
        scheduler::wake();
    }

    void report_usb_storage_host(bool connected){
        if(!storage_mode.load(std::memory_order_acquire)) return;
        if(storage_host.exchange(connected, std::memory_order_acq_rel) != connected){
            usb_change_pending.store(true, std::memory_order_release);
            scheduler::wake();
        }
    }
}
