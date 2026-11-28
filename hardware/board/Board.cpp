#include "Board.h"

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <cstdlib>

namespace hardware::board {
    namespace {
        i2c_master_bus_handle_t i2c_handle = nullptr;
        constexpr spi_host_device_t shared_spi_host = SPI2_HOST;
        StaticSemaphore_t spi_gate_storage{};
        SemaphoreHandle_t spi_gate = nullptr;
    }

    void init(){
        if(spi_gate != nullptr) return;

        // Initialize the common I2C bus once. Drivers register their own addresses.
        i2c_master_bus_config_t i2c_config{};
        i2c_config.i2c_port = I2C_NUM_0;
        i2c_config.sda_io_num = pins::i2c_sda;
        i2c_config.scl_io_num = pins::i2c_scl;
        i2c_config.clk_source = I2C_CLK_SRC_DEFAULT;
        i2c_config.glitch_ignore_cnt = 7;
        i2c_config.flags.enable_internal_pullup = true;
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_config, &i2c_handle));

        // Deselect manually controlled SPI devices before enabling bus outputs.
        ESP_ERROR_CHECK(gpio_set_level(pins::lora_cs, 1));
        ESP_ERROR_CHECK(gpio_set_level(pins::nfc_cs, 1));
        gpio_config_t cs_config{};
        cs_config.pin_bit_mask = (1ULL << pins::lora_cs) | (1ULL << pins::nfc_cs);
        cs_config.mode = GPIO_MODE_OUTPUT;
        cs_config.pull_up_en = GPIO_PULLUP_DISABLE;
        cs_config.pull_down_en = GPIO_PULLDOWN_DISABLE;
        cs_config.intr_type = GPIO_INTR_DISABLE;
        ESP_ERROR_CHECK(gpio_config(&cs_config));

        // Leave SD CS unreserved for the SDSPI driver; pull it high when idle.
        ESP_ERROR_CHECK(gpio_reset_pin(pins::sd_cs));
        ESP_ERROR_CHECK(gpio_set_pull_mode(pins::sd_cs, GPIO_PULLUP_ONLY));
        ESP_ERROR_CHECK(gpio_set_level(pins::sd_cs, 1));

        // Shared SPI2, not the dedicated display QSPI bus.
        spi_bus_config_t spi_config{};
        spi_config.mosi_io_num = pins::spi_mosi;
        spi_config.miso_io_num = pins::spi_miso;
        spi_config.sclk_io_num = pins::spi_sck;
        spi_config.quadwp_io_num = -1;
        spi_config.quadhd_io_num = -1;
        spi_config.data4_io_num = -1;
        spi_config.data5_io_num = -1;
        spi_config.data6_io_num = -1;
        spi_config.data7_io_num = -1;
        spi_config.max_transfer_sz = 4096;
        ESP_ERROR_CHECK(spi_bus_initialize(shared_spi_host, &spi_config, SPI_DMA_CH_AUTO));

        // Protect multi-transaction SD mount/unmount and manually selected devices.
        spi_gate = xSemaphoreCreateMutexStatic(&spi_gate_storage);
        if(spi_gate == nullptr){
            ESP_LOGE("Board", "SPI mutex initialization failed");
            std::abort();
        }
        
        // Shared non-IRAM GPIO ISR service; drivers own individual handlers.
        ESP_ERROR_CHECK(gpio_install_isr_service(0));
        ESP_LOGI("Board", "Shared I2C0, SPI2 and GPIO ISR service initialized");
    }

    i2c_master_bus_handle_t i2c_bus(){ return i2c_handle; }
    spi_host_device_t spi_host(){ return shared_spi_host; }

    bool spi_lock(uint32_t timeout_ticks){
        return spi_gate != nullptr && xSemaphoreTake(spi_gate, static_cast<TickType_t>(timeout_ticks)) == pdTRUE;
    }

    void spi_unlock(){
        if(spi_gate == nullptr || xSemaphoreGive(spi_gate) != pdTRUE) std::abort();
    }
}
