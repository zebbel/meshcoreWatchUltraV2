#include "XL9555.h"
#include "Board.h"

#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include <stdint.h>
#include <cstdlib>

namespace hardware::xl9555 {
    namespace {
        constexpr uint8_t address = 0x20;
        constexpr uint8_t reg_input = 0x00;
        constexpr uint8_t reg_output = 0x02;
        constexpr uint8_t reg_polarity = 0x04;
        constexpr uint8_t reg_direction = 0x06;
        constexpr int timeout_ms = 1000;
        i2c_master_dev_handle_t device = nullptr;
        StaticSemaphore_t mutex_storage{};
        SemaphoreHandle_t mutex = nullptr;
        bool initialized = false;

        // Call only while holding the device mutex (or during exclusive startup).
        esp_err_t read_register(uint8_t reg, uint8_t &value){
            return i2c_master_transmit_receive(device, &reg, 1, &value, 1, timeout_ms);
        }

        esp_err_t update_register(uint8_t reg, uint8_t mask, bool high){
            uint8_t current = 0;
            esp_err_t err = read_register(reg, current);
            if(err != ESP_OK) return err;
            const uint8_t updated = high ? (current | mask) : (current & ~mask);
            if(updated == current) return ESP_OK;
            const uint8_t data[] = {reg, updated};
            err = i2c_master_transmit(device, data, sizeof(data), timeout_ms);
            if(err != ESP_OK) return err;
            uint8_t verify = 0;
            err = read_register(reg, verify);
            if(err != ESP_OK) return err;
            if((verify & mask) != (updated & mask)){
                ESP_LOGE("XL9555", "Register 0x%02X verification failed", reg);
                return ESP_ERR_INVALID_RESPONSE;
            }
            return ESP_OK;
        }

        uint8_t port_register(uint8_t base, uint8_t pin){ return base + pin / 8; }
        uint8_t pin_mask(uint8_t pin){ return 1U << (pin % 8); }

        esp_err_t configure_output(uint8_t pin, bool level){
            // Preload the output latch before enabling the output.
            esp_err_t err = update_register(port_register(reg_output, pin), pin_mask(pin), level);
            if(err == ESP_OK) err = update_register(port_register(reg_direction, pin), pin_mask(pin), false);
            return err;
        }

        esp_err_t lock_device(){
            if(mutex == nullptr) return ESP_ERR_INVALID_STATE;
            return xSemaphoreTake(mutex, portMAX_DELAY) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
        }

        esp_err_t set_output(uint8_t pin, bool level){
            esp_err_t err = lock_device();
            if(err != ESP_OK) return err;
            err = configure_output(pin, level);
            xSemaphoreGive(mutex);
            return err;
        }
    }

    void init(){
        if(initialized) return;
        if(board::i2c_bus() == nullptr) ESP_ERROR_CHECK(ESP_ERR_INVALID_STATE);
        i2c_device_config_t config{};
        config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        config.device_address = address;
        config.scl_speed_hz = 100000;
        ESP_ERROR_CHECK(i2c_master_bus_add_device(board::i2c_bus(), &config, &device));
        mutex = xSemaphoreCreateMutexStatic(&mutex_storage);
        if(mutex == nullptr) std::abort();

        // Startup is exclusive; no other task may access this driver yet.
        uint8_t direction0 = 0;
        uint8_t direction1 = 0;
        ESP_ERROR_CHECK(read_register(reg_direction, direction0));
        ESP_ERROR_CHECK(read_register(reg_direction + 1, direction1));
        ESP_LOGI("XL9555", "Detected at 0x20, initial directions P0=0x%02X P1=0x%02X", direction0, direction1);
        ESP_ERROR_CHECK(configure_output(board::expander::haptic_en, false));
        ESP_ERROR_CHECK(configure_output(board::expander::display_en, false));
        const uint8_t pin = board::expander::sd_detect;
        ESP_ERROR_CHECK(update_register(port_register(reg_direction, pin), pin_mask(pin), true));
        initialized = true;
        ESP_LOGI("XL9555", "Initialized: haptic disabled, display disabled, SD detect input");
    }

    esp_err_t set_haptic_enabled(bool enabled){ return set_output(board::expander::haptic_en, enabled); }
    esp_err_t set_display_enabled(bool enabled){ return set_output(board::expander::display_en, enabled); }
    esp_err_t set_touch_reset(bool released){ return set_output(board::expander::touch_rst, released); }
    esp_err_t set_lora_antenna(bool external){ return set_output(board::expander::lora_rf_sw, !external); }

    esp_err_t is_sd_inserted(bool &inserted){
        esp_err_t err = lock_device();
        if(err != ESP_OK) return err;
        const uint8_t pin = board::expander::sd_detect;
        const uint8_t mask = pin_mask(pin);
        uint8_t direction = 0;
        uint8_t polarity = 0;
        uint8_t input = 0;
        err = read_register(port_register(reg_direction, pin), direction);
        if(err == ESP_OK && !(direction & mask)) err = ESP_ERR_INVALID_STATE;
        if(err == ESP_OK) err = read_register(port_register(reg_polarity, pin), polarity);
        if(err == ESP_OK) err = read_register(port_register(reg_input, pin), input);
        if(err == ESP_OK) inserted = ((input ^ polarity) & mask) == 0;
        xSemaphoreGive(mutex);
        return err;
    }
}
