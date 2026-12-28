#include "AXP2101.h"
#include "AXP2101PowerOff.h"
#include "AXP2101KeyPolicy.h"
#include "AXP2101SleepPolicy.h"
#include "AXP2101RefreshPolicy.h"
#include "StartupRecovery.h"
#include "Board.h"
#include "NVS.h"
#include "EventBus.h"
#include "Scheduler.h"

#include "esp_log.h"
#include "esp_sleep.h"
#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <cstdlib>
#include <limits>

namespace hardware::axp2101 {
    namespace {
        constexpr uint8_t address = 0x34;
        constexpr uint8_t rail_enable = 0x90;
        constexpr uint8_t release_key = 0x01; // PWRON positive edge
        constexpr uint8_t press_key = 0x02;   // PWRON negative edge
        constexpr uint8_t long_key = 0x04;
        constexpr uint8_t short_key = 0x08;
        constexpr uint8_t key_irqs = release_key | press_key | long_key | short_key;
        constexpr uint8_t vbus_irqs = detail::vbus_irq_mask;
        static_assert(key_irqs == detail::key_irq_mask);
        constexpr int64_t retry_us = 100000;
        constexpr int64_t battery_interval_us = 60000000;
        constexpr int64_t usb_interval_us = 10000000;
        i2c_master_dev_handle_t device = nullptr;
        StaticSemaphore_t mutex_storage{};
        SemaphoreHandle_t mutex = nullptr;
        portMUX_TYPE state_lock = portMUX_INITIALIZER_UNLOCKED;
        BatteryState cached{};
        PowerKeyState key_state{};
        int64_t next_sample = 0;
        int64_t next_irq_retry = 0;
        int64_t next_event_retry = 0;
        bool irq_retry = false;
        bool irq_latched = false; // Protected by state_lock; retained even if GPIO7 rises.
        bool host_refresh_pending = false;
        bool irq_armed = false;
        detail::PowerRefresh transition{};
        detail::VbusSleepPolicy vbus_policy{};
        int64_t boot_probe_until = 0;
        bool pending_irq(bool consume = false){
            portENTER_CRITICAL(&state_lock);
            const bool pending = irq_latched;
            if(consume) irq_latched = false;
            portEXIT_CRITICAL(&state_lock);
            return pending;
        }
        bool announced_charger = false;
        bool charger_known = false;
        bool charger_target = false;
        uint8_t last_input_flags = 0xff; // Main only; log first valid sample and changes.
        bool last_sample_valid = false;
        uint32_t pending_keys = 0;

        struct Guard {
            Guard(){ if(xSemaphoreTake(mutex, portMAX_DELAY) != pdTRUE) std::abort(); }
            ~Guard(){ xSemaphoreGive(mutex); }
            Guard(const Guard &) = delete;
            Guard &operator=(const Guard &) = delete;
        };

        esp_err_t read(uint8_t reg, uint8_t *data, size_t length){ return i2c_master_transmit_receive(device, &reg, 1, data, length, 100); }
        esp_err_t write(uint8_t reg, uint8_t value){
            uint8_t data[] = {reg, value};
            return i2c_master_transmit(device, data, sizeof(data), 100);
        }
        esp_err_t update(uint8_t reg, uint8_t mask, uint8_t value){
            uint8_t current = 0;
            esp_err_t err = read(reg, &current, 1);
            if(err != ESP_OK) return err;
            const uint8_t desired = (current & ~mask) | (value & mask);
            if(current == desired) return ESP_OK;
            err = write(reg, desired);
            if(err != ESP_OK) return err;
            err = read(reg, &current, 1);
            if(err != ESP_OK) return err;
            return (current & mask) == (desired & mask) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
        }
        bool valid_rail(Rail rail){
            const auto bit = static_cast<uint8_t>(rail);
            return bit < 8 && bit != 6;
        }

        // Original LilyGO T-Watch Ultra gauge model, from LilyGoLib (MIT),
        // retained from meshcoreWatchUltra hardware/AXP2101/AXP2101.cpp.
        constexpr uint8_t gauge_model[128] = {
            0x01,0xf5,0x40,0x00,0x1b,0x1e,0x28,0x0f,0x0c,0x1e,0x32,0x02,0x14,0x05,0x0a,0x04,
            0x74,0xfc,0xf4,0x0d,0x43,0x10,0x52,0xfb,0xa6,0x01,0xea,0x04,0x64,0x06,0x52,0x06,
            0x18,0x0a,0xe7,0x0f,0x9f,0x0f,0x51,0x09,0xf7,0x0e,0x89,0x0e,0x71,0x04,0x58,0x04,
            0x43,0x09,0x32,0x0e,0x1c,0x0e,0x14,0x09,0x04,0x0d,0xe9,0x0d,0xde,0x03,0xc8,0x03,
            0xb3,0x08,0x9d,0x0d,0x79,0x0d,0x3a,0x07,0xf5,0x9e,0x56,0x47,0x36,0x20,0x24,0x17,
            0xc5,0x98,0x7e,0x66,0x4e,0x44,0x38,0x1a,0x12,0x0a,0xf6,0x00,0x00,0xf6,0x00,0xf6,
            0x00,0xfb,0x00,0x00,0xfb,0x00,0x00,0xfb,0x00,0x00,0xf6,0x00,0x00,0xf6,0x00,0xf6,
            0x00,0xfb,0x00,0x00,0xfb,0x00,0x00,0xfb,0x00,0x00,0xf6,0x00,0x00,0xf6,0x00,0xf6
        };
        esp_err_t gauge_bit(uint8_t reg, uint8_t bit, bool enabled){
            uint8_t value = 0;
            const auto err = read(reg, &value, 1);
            if(err != ESP_OK) return err;
            const uint8_t mask = 1U << bit;
            return write(reg, enabled ? value | mask : value & ~mask);
        }
        esp_err_t reset_gauge(){
            const auto err = gauge_bit(0x17, 2, true);
            return err == ESP_OK ? gauge_bit(0x17, 2, false) : err;
        }
        esp_err_t select_rom(){
            auto err = gauge_bit(0xA2, 4, false);
            if(err == ESP_OK) err = gauge_bit(0xA2, 0, false);
            if(err == ESP_OK) err = gauge_bit(0xA2, 0, true);
            return err;
        }
        esp_err_t program_model(){
            auto err = reset_gauge();
            if(err == ESP_OK) err = select_rom();
            for(uint8_t value : gauge_model){
                if(err != ESP_OK) break;
                err = write(0xA1, value);
            }
            if(err == ESP_OK) err = select_rom();
            if(err == ESP_OK) err = select_rom();
            for(uint8_t expected : gauge_model){
                if(err != ESP_OK) break;
                uint8_t actual = 0;
                err = read(0xA1, &actual, 1);
                if(err == ESP_OK && actual != expected) err = ESP_ERR_INVALID_CRC;
            }
            auto restore = gauge_bit(0xA2, 0, false);
            if(err == ESP_OK) err = restore;
            restore = gauge_bit(0xA2, 4, true);
            if(err == ESP_OK) err = restore;
            restore = reset_gauge();
            if(err == ESP_OK) err = restore;
            return err;
        }
        esp_err_t ensure_model(){
            nvs::Handle store;
            auto err = nvs::open("axp2101", nvs::Access::read_write, store);
            if(err != ESP_OK) return err;
            constexpr uint8_t version = 1;
            uint8_t previous = 0;
            size_t length = sizeof(previous);
            err = nvs::read_blob(store, "lilygo_gauge", &previous, &length);
            if(err == ESP_OK && length == sizeof(previous) && previous == version){ nvs::close(store); return ESP_OK; }
            if(err == ESP_OK || nvs::is_not_found(err)){
                err = program_model();
                if(err == ESP_OK) err = nvs::write_blob(store, "lilygo_gauge", &version, sizeof(version));
                if(err == ESP_OK) err = nvs::commit(store);
            }
            nvs::close(store);
            return err;
        }

        // Main only; the IRQ handler never accesses I2C or publishes events.
        void irq_handler(void *){
            gpio_intr_disable(board::pins::pmu_irq);
            portENTER_CRITICAL_ISR(&state_lock);
            irq_latched = true;
            portEXIT_CRITICAL_ISR(&state_lock);
            scheduler::wake_from_isr();
        }

        bool sample(bool settle = false){
            BatteryState state{};
            state.external_power_possible = true; // Unknown is never shutdown permission.
            uint8_t status[2]{};
            uint8_t voltage[2]{}, vbus[2]{};
            uint8_t percentage = 0;
            {
                Guard guard;
                state.valid = read(0x00, status, sizeof(status)) == ESP_OK;
                if(state.valid){
                    state.battery_present = (status[0] & 0x08) != 0;
                    const bool vbus_good = (status[0] & 0x20) != 0;
                    const bool vindpm = (status[1] & 0x08) != 0;
                    // Preserve Stage 6 normal charger detection for display/events.
                    // Keep shutdown eligibility independent of the display indication.
                    state.charger_connected = vbus_good && !vindpm;
                    state.charging = ((status[1] >> 5) & 3) == 1 && (status[1] & 7) <= 3;
                    state.raw_status0 = status[0];
                    state.raw_status1 = status[1];
                    bool unavailable_code = false;
                    state.vbus_read_ok = read(0x38, vbus, sizeof(vbus)) == ESP_OK;
                    if(state.vbus_read_ok){
                        state.raw_vbus_high = vbus[0]; state.raw_vbus_low = vbus[1];
                        state.vbus_mv = (static_cast<uint16_t>(vbus[0] & 0x3f) << 8) | vbus[1];
                        state.vbus_valid = (vbus[0] & 0xc0) == 0 && state.vbus_mv <= 6500;
                        unavailable_code = detail::vbus_unavailable_code(vbus[0], vbus[1]);
                    }
                    if(vbus_good || ((status[1] >> 5) & 3) == 1 || (state.vbus_valid && state.vbus_mv > detail::absent_vbus_max_mv)) state.vbus = VbusPresence::present;
                    else if(detail::VbusSleepPolicy::absent_input(state.valid, status[0], status[1], state.vbus_read_ok, state.vbus_valid, state.vbus_mv, unavailable_code)) state.vbus = VbusPresence::absent;
                    const auto now = scheduler::now_us();
                    if(now >= boot_probe_until) vbus_policy.boot_candidate = false;
                    vbus_policy.observe_boot_sample(now, state.valid, status[0], status[1],
                        state.vbus_read_ok, state.vbus_valid, state.vbus_mv, unavailable_code);
                    state.sleep_guard_required = vbus_policy.require_guard(
                        state.valid, status[0], status[1], state.vbus_read_ok, state.vbus_valid, state.vbus_mv, unavailable_code);
                    state.external_power_possible = !vbus_policy.shutdown_allowed(
                        state.valid, status[0], status[1], state.vbus_read_ok, state.vbus_valid, state.vbus_mv, unavailable_code);
                }
                if(state.battery_present){
                    if(read(0x34, voltage, sizeof(voltage)) == ESP_OK){
                        state.voltage_mv = (static_cast<uint16_t>(voltage[0] & 0x1F) << 8) | voltage[1];
                        state.voltage_valid = state.voltage_mv >= 2000 && state.voltage_mv <= 5000;
                    }
                    if(read(0xA4, &percentage, 1) == ESP_OK && percentage <= 100){
                        state.percentage = percentage;
                        state.percentage_valid = true;
                    }
                }
            }
            if(!state.valid) vbus_policy.first_absent_us = -1;
            // Explain a veto without falsely claiming that a charger is attached.
            // A successful empirical unavailable code is a usable observation,
            // unlike an I2C failure or malformed ADC result.
            if(!state.external_power_possible) state.shutdown_power = ShutdownPower::battery;
            else if(vbus_policy.host_connected || (state.valid &&
                    ((state.raw_status0 & 0x20) || ((state.raw_status1 >> 5) & 3) == 1 ||
                     (state.vbus_read_ok && state.vbus_valid && state.vbus_mv > detail::absent_vbus_max_mv))))
                state.shutdown_power = ShutdownPower::external;
            else if(state.valid && state.vbus_read_ok && (state.vbus_valid ||
                    detail::vbus_unavailable_code(state.raw_vbus_high, state.raw_vbus_low)))
                state.shutdown_power = ShutdownPower::checking;
            state.sampled_at_us = scheduler::now_us();
            portENTER_CRITICAL(&state_lock);
            cached = state;
            portEXIT_CRITICAL(&state_lock);
            if(state.valid){
                const bool vbus_good = (status[0] & 0x20) != 0;
                const bool vindpm = (status[1] & 0x08) != 0;
                const uint8_t input_flags = (vbus_good ? 1U : 0U) | (vindpm ? 2U : 0U) |
                    (state.sleep_guard_required ? 4U : 0U) | (state.vbus_valid ? 8U : 0U);
                if(!last_sample_valid || input_flags != last_input_flags){
                    last_input_flags = input_flags;
                    ESP_LOGI("AXP2101", "VBUS status: raw00=0x%02x raw01=0x%02x good=%u VINDPM=%u direction=%u vbus_mv=%u adc_valid=%u charger_connected=%u external_power_possible=%u sleep_guard=%u",
                             unsigned(state.raw_status0), unsigned(state.raw_status1), unsigned(vbus_good), unsigned(vindpm),
                             unsigned((status[1] >> 5) & 3), unsigned(state.vbus_mv), unsigned(state.vbus_valid),
                             unsigned(state.charger_connected), unsigned(state.external_power_possible), unsigned(state.sleep_guard_required));
                }
                charger_target = state.charger_connected;
                if(!charger_known){ announced_charger = charger_target; charger_known = true; }
            }
            if(!state.valid && last_sample_valid) ESP_LOGW("AXP2101", "PMU status invalid; sleep guard required");
            last_sample_valid = state.valid;
            transition.observe(state.sampled_at_us, state.valid, state.charger_connected,
                               state.sleep_guard_required, settle);
            next_sample = state.sampled_at_us + (!state.valid ? retry_us : state.sleep_guard_required ? usb_interval_us : battery_interval_us);
            if(vbus_policy.boot_probe_pending() && state.sampled_at_us < boot_probe_until){
                const auto probe = state.sampled_at_us + detail::VbusSleepPolicy::boot_probe_spacing_us;
                if(probe < next_sample) next_sample = probe;
            }
            return state.valid;
        }

        void record_keys(uint8_t flags) {
            if(!flags) return;
            const bool pressed = (flags & press_key) != 0;
            const bool released = (flags & release_key) != 0;
            const auto now = scheduler::now_us();
            portENTER_CRITICAL(&state_lock);
            if(pressed) ++key_state.press_sequence;
            if(released) ++key_state.release_sequence;
            if(flags & short_key) ++key_state.short_sequence;
            if(flags & long_key) ++key_state.long_sequence;
            if(pressed && released) key_state.level_known = false;
            else if(pressed || released) {
                key_state.level_known = true;
                key_state.pressed = pressed;
            }
            key_state.observed_at_us = now;
            portEXIT_CRITICAL(&state_lock);
            // PMU latches do not preserve order. Publish hints in fixed order,
            // with cached state already updated; never infer missing edges.
            unsigned dropped = 0;
            if(pressed && !events::publish(events::ButtonPressed{events::ButtonId::power})) ++dropped;
            if((flags & long_key) && !events::publish(events::ButtonLongPressed{events::ButtonId::power})) ++dropped;
            if(released && !events::publish(events::ButtonReleased{events::ButtonId::power})) ++dropped;
            if(dropped) {
                portENTER_CRITICAL(&state_lock);
                key_state.dropped_events += dropped;
                portEXIT_CRITICAL(&state_lock);
            }
        }

        bool service_irq(){
            uint8_t owned = 0;
            uint8_t flags[3]{};
            uint8_t keys = 0;
            {
                Guard guard;
                if(read(0x48, flags, sizeof(flags)) != ESP_OK){ vbus_policy.irq_uncertain(); return false; }
                // Only enabled/owned status bits are acknowledged (W1C).
                owned = flags[1] & detail::owned_irq_mask;
                keys = owned & key_irqs;
                if((keys & short_key) && pending_keys == std::numeric_limits<uint32_t>::max()){ vbus_policy.irq_uncertain(); return false; }
                if(owned && write(detail::irq_status_register, owned) != ESP_OK){ vbus_policy.irq_uncertain(); return false; }
                if(keys & short_key) ++pending_keys;
            }
            // Retain acknowledged VBUS evidence before sampling power.
            vbus_policy.observe_irq(owned);
            if(owned & vbus_irqs){
                // Opposite flags can coalesce. Never invent ordering.
                if((owned & vbus_irqs) != vbus_irqs)
                    transition.begin(scheduler::now_us(), (owned & 0x80) != 0);
                ESP_LOGI("AXP2101", "VBUS IRQ: raw48=0x%02x raw49=0x%02x raw4a=0x%02x insert=%u remove=%u",
                    unsigned(flags[0]), unsigned(flags[1]), unsigned(flags[2]),
                    unsigned(bool(owned & 0x80)), unsigned(bool(owned & 0x40)));
            }
            record_keys(keys); // Outside I2C guard, even if sampling fails later.
            // Refresh even after a retry with no remaining status flags.
            if(!sample()) return false;
            if(gpio_get_level(board::pins::pmu_irq) == 0) return false;
            ESP_ERROR_CHECK(gpio_intr_enable(board::pins::pmu_irq));
            irq_armed = true;
            return true;
        }

        void flush_events(){
            if(charger_known && announced_charger != charger_target){
                const bool accepted = charger_target ? events::publish(events::ChargerConnected{}) : events::publish(events::ChargerDisconnected{});
                if(!accepted) return;
                announced_charger = charger_target;
            }
            // Bound work per main pass; retain unaccepted keys.
            for(unsigned i = 0; i < 4 && pending_keys != 0; ++i){
                if(!events::publish(events::PowerKeyShortPressed{})) return;
                --pending_keys;
            }
        }
    }

    namespace {
        // A persistent startup fault must not release Startup or enter an
        // automatic reset loop. Main is not a watchdog subscriber; idle tasks
        // remain runnable. Keep System's initial fail-closed USB/PMU guard.
        [[noreturn]] void stop_startup(const char *step, esp_err_t error){
            ESP_LOGE("AXP2101", "Startup stopped at %s: %s; disconnect USB and power-cycle with POWER key", step, esp_err_to_name(error));
            for(;;) vTaskSuspend(nullptr);
        }
        void require_startup(const char *step, esp_err_t error){
            if(error != ESP_OK) stop_startup(step, error);
        }
    }

    void init(bool usb_host_connected){
        if(device != nullptr) stop_startup("duplicate initialization", ESP_ERR_INVALID_STATE);
        vbus_policy.observe_host(usb_host_connected);
        mutex = xSemaphoreCreateMutexStatic(&mutex_storage);
        if(mutex == nullptr) stop_startup("PMU mutex", ESP_ERR_NO_MEM);
        i2c_device_config_t config{};
        config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        config.device_address = address;
        config.scl_speed_hz = 100000;
        require_startup("I2C device registration", i2c_master_bus_add_device(board::i2c_bus(), &config, &device));
        bool model_attempted = false;
        const auto result = detail::recover_startup([&](){
            return detail::configure_startup(read, write, update, [&](){
                if(model_attempted) return;
                model_attempted = true;
                const auto error = ensure_model();
                if(error != ESP_OK) ESP_LOGW("AXP2101", "Fuel-gauge model setup failed: %s", esp_err_to_name(error));
            });
        }, [](unsigned attempt){
            // Exclusive startup bus: XL9555 and all remaining devices are not
            // initialized yet. Never reset this shared bus during runtime.
            const auto error = i2c_master_bus_reset(board::i2c_bus());
            if(error != ESP_OK) ESP_LOGW("AXP2101", "Startup I2C bus reset failed: %s", esp_err_to_name(error));
            vTaskDelay(pdMS_TO_TICKS(50 * attempt));
        }, [](unsigned attempt, const detail::StartupResult &failure){
            ESP_LOGW("AXP2101", "Startup attempt %u/%u: %s reg=0x%02x: %s", attempt,
                     detail::startup_attempts, failure.step, unsigned(failure.reg), esp_err_to_name(failure.error));
        });
        require_startup(result.step, result.error);
        ESP_LOGI("AXP2101", "POWER key: 2s IRQ, 10s hardware cutoff configured and read back");
        ESP_LOGI("AXP2101", "VBUS/POWER IRQ enable 0x41=0x%02x verified", unsigned(detail::owned_irq_mask));
        boot_probe_until = scheduler::now_us() + 15000000;
        sample(); // Establish initial state without a synthetic connection event.

        gpio_config_t irq{};
        irq.pin_bit_mask = 1ULL << board::pins::pmu_irq;
        irq.mode = GPIO_MODE_INPUT;
        irq.pull_up_en = GPIO_PULLUP_ENABLE;
        irq.intr_type = GPIO_INTR_DISABLE;
        require_startup("IRQ GPIO configuration", gpio_config(&irq));
        // Keep the IRQ input active during light sleep (no separate sleep pad config).
        require_startup("IRQ sleep pin", gpio_sleep_sel_dis(board::pins::pmu_irq));
        require_startup("IRQ GPIO wake", gpio_wakeup_enable(board::pins::pmu_irq, GPIO_INTR_LOW_LEVEL));
        require_startup("GPIO wake source", esp_sleep_enable_gpio_wakeup());
        // Board owns the shared non-IRAM GPIO ISR service.
        require_startup("IRQ trigger", gpio_set_intr_type(board::pins::pmu_irq, GPIO_INTR_LOW_LEVEL));
        require_startup("IRQ handler", gpio_isr_handler_add(board::pins::pmu_irq, irq_handler, nullptr));
        // Arm even when the line starts high. Otherwise the first VBUS edge
        // would be missed until an unrelated Main deadline samples it.
        require_startup("IRQ arm", gpio_intr_enable(board::pins::pmu_irq));
        irq_armed = true;
        // Check a pending low level on the first runtime pass, even if IRQ arrived at boot.
        scheduler::wake();
        ESP_LOGI("AXP2101", "Initialized, chip ID 0x4A");
    }

    void request_usb_refresh(bool host_connected){
        vbus_policy.observe_host(host_connected);
        host_refresh_pending = true;
        transition.begin(scheduler::now_us(), host_connected);
        ESP_LOGI("AXP2101", "USB host %s: request PMU refresh", host_connected ? "connected" : "disconnected");
    }

    void loop(){
        const int64_t now = scheduler::now_us();
        const bool host_refresh = host_refresh_pending;
        host_refresh_pending = false;
        // A latched ISR remains work even if GPIO7 has returned high.
        if(host_refresh || ((irq_retry || pending_irq() || gpio_get_level(board::pins::pmu_irq) == 0) && (!irq_retry || now >= next_irq_retry))){
            ESP_ERROR_CHECK(gpio_intr_disable(board::pins::pmu_irq));
            irq_armed = false;
            pending_irq(true);
            // Host refresh also checks latched PMU status even when GPIO7 high.
            irq_retry = !service_irq();
            if(irq_retry) {
                // A failed/unserviced IRQ makes edge-derived position uncertain.
                portENTER_CRITICAL(&state_lock);
                key_state.level_known = false;
                portEXIT_CRITICAL(&state_lock);
                next_irq_retry = scheduler::now_us() + retry_us;
            }
        }
        if(transition.due(scheduler::now_us())) sample(true);
        else if(now >= next_sample) sample();
        if(irq_retry || pending_irq() || gpio_get_level(board::pins::pmu_irq) == 0){
            // An unserviced PMU IRQ may conceal insertion. Retain the sleep guard.
            portENTER_CRITICAL(&state_lock);
            cached.sleep_guard_required = true;
            cached.external_power_possible = true;
            if(cached.shutdown_power == ShutdownPower::battery)
                cached.shutdown_power = ShutdownPower::checking;
            portEXIT_CRITICAL(&state_lock);
        }
        if(now >= next_event_retry){
            flush_events();
            next_event_retry = scheduler::now_us() + retry_us;
        }
        scheduler::request_deadline(next_sample);
        if(transition.remaining) scheduler::request_deadline(transition.due_us);
        if(irq_retry) scheduler::request_deadline(next_irq_retry);
        if(pending_keys || (charger_known && announced_charger != charger_target)) scheduler::request_deadline(next_event_retry);
    }

    esp_err_t set_power(Rail rail, bool enabled){
        if(!valid_rail(rail)) return ESP_ERR_INVALID_ARG;
        if(device == nullptr) return ESP_ERR_INVALID_STATE;
        Guard guard;
        const uint8_t mask = 1U << static_cast<uint8_t>(rail);
        return update(rail_enable, mask, enabled ? mask : 0);
    }
    esp_err_t get_power(Rail rail, bool &enabled){
        enabled = false;
        if(!valid_rail(rail)) return ESP_ERR_INVALID_ARG;
        if(device == nullptr) return ESP_ERR_INVALID_STATE;
        Guard guard;
        uint8_t value = 0;
        const auto err = read(rail_enable, &value, 1);
        if(err == ESP_OK) enabled = (value & (1U << static_cast<uint8_t>(rail))) != 0;
        return err;
    }
    bool is_power_enabled(Rail rail){
        bool enabled = false;
        return get_power(rail, enabled) == ESP_OK && enabled;
    }
    namespace {
        // Main only, PMU mutex already held. Do not consume IRQ flags here;
        // the normal IRQ owner must handle any insertion/removal/key event.
        esp_err_t fresh_shutdown_check(){
            auto veto = [](){ return usb_serial_jtag_is_connected() || host_refresh_pending ||
                irq_retry || pending_irq() || !irq_armed || gpio_get_level(board::pins::pmu_irq) == 0; };
            if(veto()) return ESP_ERR_INVALID_STATE;
            uint8_t status[2]{}, adc[2]{}, flags=0;
            auto e=read(0x00,status,sizeof(status));
            if(e!=ESP_OK)return e;
            e=read(0x38,adc,sizeof(adc));
            if(e!=ESP_OK)return e;
            const uint16_t mv=(static_cast<uint16_t>(adc[0]&0x3f)<<8)|adc[1];
            const bool valid=(adc[0]&0xc0)==0 && mv<=6500;
            if(!vbus_policy.shutdown_allowed(true,status[0],status[1],true,valid,mv,
                detail::vbus_unavailable_code(adc[0],adc[1])))return ESP_ERR_INVALID_STATE;
            e=read(detail::irq_status_register,&flags,1);
            if(e!=ESP_OK)return e;
            if((flags&detail::owned_irq_mask)||veto())return ESP_ERR_INVALID_STATE;
            return ESP_OK;
        }
    }
    esp_err_t validate_shutdown_power(){
        if(device == nullptr)return ESP_ERR_INVALID_STATE;
        Guard guard;
        return fresh_shutdown_check();
    }
    esp_err_t power_off(){
        if(device == nullptr) return ESP_ERR_INVALID_STATE;
        Guard guard;
        // Final fresh interlock under the PMU lock. Never cut a peripheral rail
        // behind its driver; ALDO2 (display/touch) may remain on until power-off.
        uint8_t rails=0;
        auto e=read(rail_enable,&rails,1);
        if(e!=ESP_OK)return e;
        if(rails & 0xBD)return ESP_ERR_INVALID_STATE;
        // Read configuration before the final fresh check, so the very next
        // I2C transaction on success is the requested power-off write.
        return detail::request_power_off(read,[](uint8_t reg,uint8_t value){
            const auto checked=fresh_shutdown_check();
            return checked==ESP_OK ? write(reg,value) : checked;
        });
    }
    PowerKeyState get_power_key_state(){
        portENTER_CRITICAL(&state_lock);
        const auto state = key_state;
        portEXIT_CRITICAL(&state_lock);
        return state;
    }
    BatteryState get_battery_state(){
        portENTER_CRITICAL(&state_lock);
        const auto state = cached;
        portEXIT_CRITICAL(&state_lock);
        return state;
    }
}
