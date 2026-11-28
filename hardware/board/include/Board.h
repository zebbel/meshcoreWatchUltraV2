#pragma once

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include <stdint.h>

namespace hardware::board {
    namespace pins {
        // Shared I2C0 and SPI2 buses.
        constexpr gpio_num_t i2c_sda = GPIO_NUM_3;
        constexpr gpio_num_t i2c_scl = GPIO_NUM_2;
        constexpr gpio_num_t spi_mosi = GPIO_NUM_34;
        constexpr gpio_num_t spi_miso = GPIO_NUM_33;
        constexpr gpio_num_t spi_sck = GPIO_NUM_35;

        // SX1262 and shared SPI chip selects.
        constexpr gpio_num_t lora_cs = GPIO_NUM_36;
        constexpr gpio_num_t lora_rst = GPIO_NUM_47;
        constexpr gpio_num_t lora_busy = GPIO_NUM_48;
        constexpr gpio_num_t lora_dio1 = GPIO_NUM_14;
        constexpr gpio_num_t sd_cs = GPIO_NUM_21;
        constexpr gpio_num_t nfc_cs = GPIO_NUM_4;
        constexpr gpio_num_t nfc_irq = GPIO_NUM_5;

        // Dedicated display QSPI.
        constexpr gpio_num_t display_cs = GPIO_NUM_41;
        constexpr gpio_num_t display_sck = GPIO_NUM_40;
        constexpr gpio_num_t display_d0 = GPIO_NUM_38;
        constexpr gpio_num_t display_d1 = GPIO_NUM_39;
        constexpr gpio_num_t display_d2 = GPIO_NUM_42;
        constexpr gpio_num_t display_d3 = GPIO_NUM_45;
        constexpr gpio_num_t display_rst = GPIO_NUM_37;
        constexpr gpio_num_t display_te = GPIO_NUM_6;

        // Peripheral interrupts and user button.
        constexpr gpio_num_t touch_irq = GPIO_NUM_12;
        constexpr gpio_num_t pmu_irq = GPIO_NUM_7;
        constexpr gpio_num_t rtc_irq = GPIO_NUM_1;
        constexpr gpio_num_t motion_irq = GPIO_NUM_8;
        constexpr gpio_num_t boot_button = GPIO_NUM_0;

        // GPS UART directions from the ESP32-S3.
        constexpr gpio_num_t gps_tx = GPIO_NUM_43;
        constexpr gpio_num_t gps_rx = GPIO_NUM_44;
        constexpr gpio_num_t gps_pps = GPIO_NUM_13;

        // Audio and reserved native USB pins.
        constexpr gpio_num_t mic_clk = GPIO_NUM_17;
        constexpr gpio_num_t mic_data = GPIO_NUM_18;
        constexpr gpio_num_t i2s_bclk = GPIO_NUM_9;
        constexpr gpio_num_t i2s_wclk = GPIO_NUM_10;
        constexpr gpio_num_t i2s_dout = GPIO_NUM_11;
        constexpr gpio_num_t usb_dm = GPIO_NUM_19;
        constexpr gpio_num_t usb_dp = GPIO_NUM_20;
    }

    // XL9555 linear pin indices, not ESP32 GPIO numbers.
    namespace expander {
        constexpr uint8_t haptic_en = 6;
        constexpr uint8_t display_en = 7;
        constexpr uint8_t touch_rst = 8;
        constexpr uint8_t sd_detect = 10;
        constexpr uint8_t lora_rf_sw = 11;
    }

    // Main-only startup, before peripheral drivers are initialized.
    void init();
    i2c_master_bus_handle_t i2c_bus();
    spi_host_device_t spi_host();

    // Task-context exclusion for complete shared SPI operations.
    // Acquire before any SPI driver bus lock; release from the same task.
    bool spi_lock(uint32_t timeout_ticks);
    void spi_unlock();
}
