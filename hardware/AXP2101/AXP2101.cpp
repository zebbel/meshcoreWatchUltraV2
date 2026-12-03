#include "AXP2101.h"
#include "AXP2101PowerOff.h"
#include "AXP2101KeyPolicy.h"
#include "Board.h"
#include "NVS.h"
#include "EventBus.h"
#include "Scheduler.h"

#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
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
        constexpr uint8_t vbus_irqs = 0xC0;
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
        bool announced_charger = false;
        bool charger_known = false;
        bool charger_target = false;
        uint8_t last_input_flags = 0xff; // Main only; log first valid sample and changes.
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
            scheduler::wake_from_isr();
        }

        bool sample(){
            BatteryState state{};
            uint8_t status[2]{};
            uint8_t voltage[2]{};
            uint8_t percentage = 0;
            {
                Guard guard;
                state.valid = read(0x00, status, sizeof(status)) == ESP_OK;
                if(state.valid){
                    state.battery_present = (status[0] & 0x08) != 0;
                    const bool vbus_good = (status[0] & 0x20) != 0;
                    const bool vindpm = (status[1] & 0x08) != 0;
                    // Preserve Stage 6 normal charger detection for display/events.
                    // Safety consumers must continue to treat either bit conservatively.
                    state.charger_connected = vbus_good && !vindpm;
                    state.external_power_possible = vbus_good || vindpm;
                    state.charging = ((status[1] >> 5) & 3) == 1 && (status[1] & 7) <= 3;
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
            state.sampled_at_us = scheduler::now_us();
            portENTER_CRITICAL(&state_lock);
            cached = state;
            portEXIT_CRITICAL(&state_lock);
            if(state.valid){
                const bool vbus_good = (status[0] & 0x20) != 0;
                const bool vindpm = (status[1] & 0x08) != 0;
                const uint8_t input_flags = (vbus_good ? 1U : 0U) | (vindpm ? 2U : 0U);
                if(input_flags != last_input_flags){
                    last_input_flags = input_flags;
                    ESP_LOGI("AXP2101", "VBUS status: good=%u VINDPM=%u charger_connected=%u external_power_possible=%u",
                             unsigned(vbus_good), unsigned(vindpm), unsigned(state.charger_connected), unsigned(state.external_power_possible));
                }
                charger_target = state.charger_connected;
                if(!charger_known){ announced_charger = charger_target; charger_known = true; }
            }
            next_sample = state.sampled_at_us + (!state.valid ? retry_us : state.external_power_possible ? usb_interval_us : battery_interval_us);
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
            uint8_t flags[3]{};
            uint8_t keys = 0;
            {
                Guard guard;
                if(read(0x48, flags, sizeof(flags)) != ESP_OK) return false;
                // Only enabled/owned status bits are acknowledged (W1C).
                if((flags[0] & vbus_irqs) && write(0x48, flags[0] & vbus_irqs) != ESP_OK) return false;
                keys = flags[1] & key_irqs;
                if(keys){
                    if((keys & short_key) && pending_keys == std::numeric_limits<uint32_t>::max()) return false;
                    if(write(0x49, keys) != ESP_OK) return false;
                    if(keys & short_key) ++pending_keys;
                }
            }
            record_keys(keys); // Outside I2C guard, even if sampling fails later.
            // Refresh even after a retry with no remaining status flags.
            if(!sample()) return false;
            if(gpio_get_level(board::pins::pmu_irq) == 0) return false;
            ESP_ERROR_CHECK(gpio_intr_enable(board::pins::pmu_irq));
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

    void init(){
        if(device != nullptr) std::abort();
        mutex = xSemaphoreCreateMutexStatic(&mutex_storage);
        if(mutex == nullptr) std::abort();
        i2c_device_config_t config{};
        config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        config.device_address = address;
        config.scl_speed_hz = 100000;
        ESP_ERROR_CHECK(i2c_master_bus_add_device(board::i2c_bus(), &config, &device));
        uint8_t id = 0;
        ESP_ERROR_CHECK(read(0x03, &id, 1));
        ESP_ERROR_CHECK(id == 0x4A ? ESP_OK : ESP_ERR_INVALID_RESPONSE);
        // Disable only the seven peripheral rails before configuring their voltages.
        ESP_ERROR_CHECK(update(rail_enable, 0xBF, 0));
        constexpr uint8_t regs[] = {0x92,0x93,0x94,0x95,0x96,0x97,0x99};
        for(uint8_t reg : regs) ESP_ERROR_CHECK(update(reg, 0x1F, reg == 0x95 ? 13 : 28));
        // Preserve charger settings, CPU supply and power-on timing. Configure
        // and read back 2-second IRQ / independent 10-second hardware cutoff.
        const auto key_error = detail::configure_key_policy(update);
        if(key_error == ESP_OK) ESP_LOGI("AXP2101", "POWER key: 2s IRQ, 10s hardware cutoff configured and read back");
        else ESP_LOGE("AXP2101", "POWER key policy not verified: %s", esp_err_to_name(key_error));
        ESP_ERROR_CHECK(update(0x18, 0x08, 0x08));
        ESP_ERROR_CHECK(update(0x68, 0x01, 0x01));
        ESP_ERROR_CHECK(update(0x30, 0x05, 0x05));
        const auto model_error = ensure_model();
        if(model_error != ESP_OK) ESP_LOGW("AXP2101", "Fuel-gauge model setup failed: %s", esp_err_to_name(model_error));

        // This driver is the sole owner of PMU IRQ enables; mask unrelated sources.
        ESP_ERROR_CHECK(write(0x40, 0));
        ESP_ERROR_CHECK(write(0x41, 0));
        ESP_ERROR_CHECK(write(0x42, 0));
        ESP_ERROR_CHECK(write(0x48, vbus_irqs));
        ESP_ERROR_CHECK(write(0x49, key_irqs));
        ESP_ERROR_CHECK(write(0x40, vbus_irqs));
        ESP_ERROR_CHECK(write(0x41, key_irqs));
        sample(); // Establish initial state without a synthetic connection event.

        gpio_config_t irq{};
        irq.pin_bit_mask = 1ULL << board::pins::pmu_irq;
        irq.mode = GPIO_MODE_INPUT;
        irq.pull_up_en = GPIO_PULLUP_ENABLE;
        irq.intr_type = GPIO_INTR_DISABLE;
        ESP_ERROR_CHECK(gpio_config(&irq));
        // Keep the IRQ input active during light sleep (no separate sleep pad config).
        ESP_ERROR_CHECK(gpio_sleep_sel_dis(board::pins::pmu_irq));
        ESP_ERROR_CHECK(gpio_wakeup_enable(board::pins::pmu_irq, GPIO_INTR_LOW_LEVEL));
        ESP_ERROR_CHECK(esp_sleep_enable_gpio_wakeup());
        // Board owns the shared non-IRAM GPIO ISR service.
        ESP_ERROR_CHECK(gpio_set_intr_type(board::pins::pmu_irq, GPIO_INTR_LOW_LEVEL));
        ESP_ERROR_CHECK(gpio_isr_handler_add(board::pins::pmu_irq, irq_handler, nullptr));
        // Check a pending low level on the first runtime pass, even if IRQ arrived at boot.
        scheduler::wake();
        ESP_LOGI("AXP2101", "Initialized, chip ID 0x%02X", id);
    }

    void loop(){
        const int64_t now = scheduler::now_us();
        if((irq_retry || gpio_get_level(board::pins::pmu_irq) == 0) && (!irq_retry || now >= next_irq_retry)){
            ESP_ERROR_CHECK(gpio_intr_disable(board::pins::pmu_irq));
            irq_retry = !service_irq();
            if(irq_retry) {
                // A failed/unserviced IRQ makes edge-derived position uncertain.
                portENTER_CRITICAL(&state_lock);
                key_state.level_known = false;
                portEXIT_CRITICAL(&state_lock);
                next_irq_retry = scheduler::now_us() + retry_us;
            }
        }
        if(now >= next_sample) sample();
        if(now >= next_event_retry){
            flush_events();
            next_event_retry = scheduler::now_us() + retry_us;
        }
        scheduler::request_deadline(next_sample);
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
    esp_err_t power_off(){
        if(device == nullptr) return ESP_ERR_INVALID_STATE;
        Guard guard;
        // Final fresh interlock under the PMU lock. Never cut a peripheral rail
        // behind its driver; ALDO2 (display/touch) may remain on until power-off.
        uint8_t rails=0,status[2]{};
        auto e=read(rail_enable,&rails,1);
        if(e!=ESP_OK)return e;
        if(rails & 0xBD)return ESP_ERR_INVALID_STATE;
        e=read(0x00,status,sizeof(status));
        if(e!=ESP_OK)return e;
        if(!(status[0]&0x08)||(status[0]&0x20)||(status[1]&0x08))return ESP_ERR_INVALID_STATE;
        return detail::request_power_off(read,write);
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
