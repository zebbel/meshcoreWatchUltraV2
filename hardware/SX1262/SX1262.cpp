#include "SX1262.h"
#include "Board.h"
#include "AXP2101.h"
#include "XL9555.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic>
#include <cstring>

namespace hardware::sx1262 {
    namespace {
        constexpr const char *tag = "SX1262";
        constexpr uint16_t tx_done = 0x0001, rx_done = 0x0002, header_error = 0x0020, crc_error = 0x0040;
        constexpr uint16_t cad_done = 0x0080, cad_detected = 0x0100, timeout_irq = 0x0200;
        constexpr uint16_t rx_mask = rx_done | header_error | crc_error | timeout_irq;
        constexpr uint16_t normal_mask = rx_mask | tx_done;
        // LoRa explicit RX header CRC-present flag (not the configured TX CRC).
        constexpr uint16_t rx_header_crc_register = 0x076b;
        constexpr uint8_t rx_header_crc_mask = 0x10;
        constexpr size_t transfer_size = 260;
        // Target-tested SPI timing: 4 MHz produced invalid control responses.
        constexpr int spi_clock_hz = 1000000;
        constexpr uint32_t cs_setup_us = 2, cs_hold_us = 2;
        DMA_ATTR static uint8_t spi_tx[transfer_size];
        DMA_ATTR static uint8_t spi_rx[transfer_size];
        spi_device_handle_t device = nullptr;
        std::atomic<State> state{State::off};
        std::atomic<TaskHandle_t> owner{nullptr};
        std::atomic<IrqWake> irq_wake{nullptr};
        bool powered = false, reset_configured = false, handler_added = false, wake_enabled = false;
        bool configured = false, tx_finished = false;
        esp_err_t tx_result = ESP_OK;
        int64_t tx_deadline = -1;
        Config profile{};
        constexpr unsigned read_attempts = 3;

        bool owned(){ return owner.load(std::memory_order_acquire) == xTaskGetCurrentTaskHandle(); }
        bool ready(){ return owned() && configured && state.load() != State::fault; }
        void delay_ms(uint32_t ms){ vTaskDelay(pdMS_TO_TICKS(ms) + 1); }
        void irq_handler(void *){
            // Level IRQ remains latched in the radio. Mask until owner clears it.
            gpio_intr_disable(board::pins::lora_dio1);
            const auto callback = irq_wake.load(std::memory_order_acquire);
            if(callback){ callback(); return; }
            const auto task = owner.load(std::memory_order_acquire);
            if(task){
                BaseType_t higher = pdFALSE;
                vTaskNotifyGiveFromISR(task, &higher);
                if(higher) portYIELD_FROM_ISR();
            }
        }
        esp_err_t wait_busy(){
            const int64_t deadline = esp_timer_get_time() + 200000;
            while(gpio_get_level(board::pins::lora_busy)){
                if(esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
                vTaskDelay(1);
            }
            return ESP_OK;
        }
        esp_err_t transfer(const uint8_t *tx, uint8_t *rx, size_t length){
            if(!device || !owned()) return ESP_ERR_INVALID_STATE;
            if(!tx || length == 0 || length > transfer_size) return ESP_ERR_INVALID_ARG;
            esp_err_t err = wait_busy();
            if(err != ESP_OK) return err;
            if(!board::spi_lock(pdMS_TO_TICKS(1000))) return ESP_ERR_TIMEOUT;
            err = spi_device_acquire_bus(device, portMAX_DELAY);
            if(err == ESP_OK){
                // BUSY may have changed while waiting for the shared bus. Do not wait with it locked.
                if(gpio_get_level(board::pins::lora_busy)) err = ESP_ERR_TIMEOUT;
                else{
                    spi_transaction_t transaction{};
                    transaction.length = length * 8;
                    if(length <= sizeof(transaction.tx_data)){
                        // Short control replies use the driver's inline buffers, not DMA bounce buffers.
                        transaction.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA;
                        memcpy(transaction.tx_data, tx, length);
                    }else{
                        memcpy(spi_tx, tx, length);
                        memset(spi_rx, 0, length);
                        transaction.tx_buffer = spi_tx;
                        transaction.rx_buffer = spi_rx;
                    }
                    err = gpio_set_level(board::pins::lora_cs, 0);
                    if(err == ESP_OK){
                        esp_rom_delay_us(cs_setup_us);
                        err = spi_device_polling_transmit(device, &transaction);
                        esp_rom_delay_us(cs_hold_us);
                    }
                    const auto deselect = gpio_set_level(board::pins::lora_cs, 1);
                    if(err == ESP_OK) err = deselect;
                    if(err == ESP_OK){
                        const auto *received = length <= sizeof(transaction.rx_data) ? transaction.rx_data : spi_rx;
                        if(rx) memcpy(rx, received, length);
                    }
                }
                spi_device_release_bus(device);
            }
            board::spi_unlock();
            if(err != ESP_OK) return err;
            // SX1262 T_SW: BUSY can rise up to 600 ns after NSS rises.
            esp_rom_delay_us(1);
            err = wait_busy();
            return err;
        }
        template<size_t N> esp_err_t command(const uint8_t (&tx)[N]){ return transfer(tx, nullptr, N); }
        esp_err_t standby(){ const uint8_t cmd[] = {0x80, 0x01}; return command(cmd); }
        bool command_failed(uint8_t raw){
            const uint8_t status = raw & 0x0e;
            return status == 0x06 || status == 0x08 || status == 0x0a;
        }
        bool valid_mode(uint8_t raw){
            const uint8_t mode = raw & 0x70;
            return mode >= 0x20 && mode <= 0x60;
        }
        esp_err_t read_status_byte(uint8_t &raw){
            const uint8_t cmd[] = {0xc0, 0};
            esp_err_t err = ESP_ERR_INVALID_RESPONSE;
            for(unsigned attempt = 1; attempt <= read_attempts; ++attempt){
                uint8_t rx[2]{};
                err = transfer(cmd, rx, sizeof(cmd));
                if(err == ESP_OK){
                    raw = rx[1];
                    if(valid_mode(raw) && !command_failed(raw)) return ESP_OK;
                    err = ESP_ERR_INVALID_RESPONSE;
                }
                if(attempt < read_attempts) vTaskDelay(1);
            }
            return err;
        }
        esp_err_t get_irq(uint16_t &flags){
            const uint8_t cmd[] = {0x12, 0, 0, 0};
            esp_err_t err = ESP_ERR_INVALID_RESPONSE;
            for(unsigned attempt = 1; attempt <= read_attempts; ++attempt){
                uint8_t rx[4]{};
                err = transfer(cmd, rx, sizeof(cmd));
                if(err == ESP_OK){
                    const uint16_t value = (uint16_t(rx[2]) << 8) | rx[3];
                    // SX1262 defines IRQ bits 0-9. Reject reserved bits and invalid command replies.
                    if(!(value & 0xfc00) && valid_mode(rx[1]) && !command_failed(rx[1])){ flags = value; return ESP_OK; }
                    err = ESP_ERR_INVALID_RESPONSE;
                }
                if(attempt < read_attempts) vTaskDelay(1);
            }
            return err;
        }
        esp_err_t clear_irq(uint16_t flags){
            const uint8_t cmd[] = {0x02, uint8_t(flags >> 8), uint8_t(flags)};
            return command(cmd);
        }
        esp_err_t map_irq(uint16_t mask){
            const uint8_t cmd[] = {0x08, uint8_t(mask >> 8), uint8_t(mask), uint8_t(mask >> 8), uint8_t(mask), 0, 0, 0, 0};
            return command(cmd);
        }
        esp_err_t packet_length(uint8_t length, const Config &c){
            const uint8_t cmd[] = {0x8c, uint8_t(c.preamble_symbols >> 8), uint8_t(c.preamble_symbols), 0, length, uint8_t(c.crc_enabled), 0};
            return command(cmd);
        }
        esp_err_t fault(esp_err_t err){
            state.store(State::fault);
            // Stop RF and avoid an asserted IRQ keeping the system awake.
            if(handler_added) gpio_intr_disable(board::pins::lora_dio1);
            if(wake_enabled && gpio_wakeup_disable(board::pins::lora_dio1) == ESP_OK) wake_enabled = false;
            if(reset_configured) gpio_set_level(board::pins::lora_rst, 0);
            configured = false;
            ESP_LOGE(tag, "Radio fault: %s; shutdown/reinitialize required", esp_err_to_name(err));
            return err;
        }
        esp_err_t resume_rx(){
            esp_err_t err = standby();
            if(err == ESP_OK) err = packet_length(255, profile);
            if(err == ESP_OK) err = map_irq(normal_mask);
            if(err == ESP_OK) err = clear_irq(0xffff);
            const uint8_t cmd[] = {0x82, 0xff, 0xff, 0xff};
            if(err == ESP_OK) err = command(cmd);
            if(err == ESP_OK) err = gpio_intr_enable(board::pins::lora_dio1);
            if(err != ESP_OK) return fault(err);
            state.store(State::receiving);
            return ESP_OK;
        }
        // Called only after a persistent RX inconsistency or failed IRQ read.
        // Never retry an RF write blindly; explicitly restart and verify the receiver.
        esp_err_t recover_rx(esp_err_t cause, uint8_t *verified_status = nullptr){
            ESP_LOGW(tag, "Recovering continuous RX: %s", esp_err_to_name(cause));
            auto err = resume_rx();
            if(err != ESP_OK) return err;
            uint8_t raw = 0;
            err = read_status_byte(raw);
            if(err == ESP_OK && (raw & 0x70) != 0x50) err = ESP_ERR_INVALID_RESPONSE;
            if(err != ESP_OK) return fault(err);
            if(verified_status) *verified_status = raw;
            ESP_LOGI(tag, "Continuous RX recovered");
            return ESP_OK;
        }
        // Called only for a completed RX after freezing the radio in standby.
        // In explicit header mode a transmitter may omit the payload CRC even
        // when our own packet parameters enable it. A clear CRC-error IRQ alone
        // is therefore insufficient. Require a positive header indication.
        esp_err_t require_rx_payload_crc(){
            const uint8_t cmd[] = {0x1d, uint8_t(rx_header_crc_register >> 8),
                uint8_t(rx_header_crc_register), 0, 0};
            uint8_t rx[sizeof(cmd)]{};
            const auto err = transfer(cmd, rx, sizeof(cmd));
            if(err != ESP_OK) return err;
            // ReadRegister: status in the address-following dummy byte,
            // then register data. Never trust data from an invalid reply.
            const uint8_t mode = rx[3] & 0x70;
            if((mode != 0x20 && mode != 0x30) || command_failed(rx[3])) return ESP_ERR_INVALID_RESPONSE;
            return (rx[4] & rx_header_crc_mask) ? ESP_OK : ESP_ERR_INVALID_CRC;
        }
        esp_err_t read_packet(Packet &packet){
            auto err = require_rx_payload_crc();
            if(err != ESP_OK) return err;
            const uint8_t buf_cmd[] = {0x13, 0, 0, 0}; uint8_t buf[4]{};
            err = transfer(buf_cmd, buf, sizeof(buf_cmd));
            if(err != ESP_OK) return err;
            if(!valid_mode(buf[1]) || command_failed(buf[1]) || !buf[2]){
                return ESP_ERR_INVALID_RESPONSE;
            }
            uint8_t cmd[transfer_size] = {0x1e, buf[3], 0}; uint8_t rx[transfer_size]{};
            err = transfer(cmd, rx, size_t(buf[2]) + 3);
            if(err != ESP_OK) return err;
            const uint8_t stat_cmd[] = {0x14, 0, 0, 0, 0}; uint8_t stat[5]{};
            err = transfer(stat_cmd, stat, sizeof(stat_cmd));
            if(err != ESP_OK) return err;
            if(!valid_mode(stat[1]) || command_failed(stat[1])){
                return ESP_ERR_INVALID_RESPONSE;
            }
            packet.length = buf[2];
            memcpy(packet.data, rx + 3, packet.length);
            packet.rssi_dbm = -float(stat[2]) / 2.0f;
            packet.snr_db = float(int8_t(stat[3])) / 4.0f;
            return ESP_OK;
        }
        bool calibration(uint32_t hz, uint8_t &a, uint8_t &b){
            if(hz >= 902000000 && hz <= 928000000){ a=0xe1; b=0xe9; }
            else if(hz >= 863000000 && hz <= 870000000){ a=0xd7; b=0xdb; }
            else if(hz >= 779000000 && hz <= 787000000){ a=0xc1; b=0xc5; }
            else if(hz >= 470000000 && hz <= 510000000){ a=0x75; b=0x81; }
            else if(hz >= 430000000 && hz <= 440000000){ a=0x6b; b=0x6f; }
            else return false;
            return true;
        }
        // Stop RX without discarding a frame completed during transition to standby.
        esp_err_t pause_rx(bool &pending){
            pending = false;
            uint16_t flags = 0;
            auto err = get_irq(flags);
            if(err != ESP_OK) return err;
            if(flags & rx_mask){ pending = true; return ESP_OK; }
            err = standby();
            if(err == ESP_OK) err = get_irq(flags);
            if(err != ESP_OK) return err;
            // Logical RX ownership retained until poll_receive drains the latched frame.
            pending = (flags & rx_mask) != 0;
            return ESP_OK;
        }
        void retain_first(esp_err_t &first, esp_err_t next){ if(first == ESP_OK) first = next; }
        esp_err_t release_resources(){
            esp_err_t err = ESP_OK;
            if(handler_added){
                retain_first(err, gpio_intr_disable(board::pins::lora_dio1));
                auto result = gpio_isr_handler_remove(board::pins::lora_dio1);
                retain_first(err, result);
                if(result == ESP_OK) handler_added = false;
            }
            if(wake_enabled){
                auto result = gpio_wakeup_disable(board::pins::lora_dio1);
                retain_first(err, result);
                if(result == ESP_OK) wake_enabled = false;
            }
            // Never disable global GPIO wake or uninstall the shared ISR service.
            // Assert reset before unregistering the SPI device to stop any RF operation.
            if(reset_configured) retain_first(err, gpio_set_level(board::pins::lora_rst, 0));
            if(device){
                retain_first(err, gpio_set_level(board::pins::lora_cs, 1));
                auto result = spi_bus_remove_device(device);
                retain_first(err, result);
                if(result == ESP_OK) device = nullptr;
            }
            if(powered){
                auto result = axp2101::set_power(axp2101::Rail::lora, false);
                retain_first(err, result);
                if(result == ESP_OK) powered = false;
            }
            configured = false; tx_finished = false; tx_deadline = -1;
            irq_wake.store(nullptr);
            if(err == ESP_OK){ owner.store(nullptr); state.store(State::off); }
            else state.store(State::fault);
            return err;
        }
    }

    bool is_available(){ const auto s = state.load(); return s != State::off && s != State::fault; }
    State get_state(){ return state.load(); }
    bool irq_pending(){ return owned() && handler_added && gpio_get_level(board::pins::lora_dio1) != 0; }
    int64_t transmit_deadline_us(){ return owned() ? tx_deadline : -1; }

    esp_err_t init(IrqWake wake){
        if(owner.load()) return owned() && is_available() ? ESP_OK : ESP_ERR_INVALID_STATE;
        owner.store(xTaskGetCurrentTaskHandle()); irq_wake.store(wake);
        esp_err_t err = ESP_OK;
        do{
            // Shutdown keeps the dedicated reset output configured and low.
            // Reuse it instead of reserving GPIO47 a second time on restart.
            err = gpio_set_level(board::pins::lora_rst, 0);
            if(err != ESP_OK) break;
            if(!reset_configured){
                gpio_config_t reset{};
                reset.pin_bit_mask = 1ULL << board::pins::lora_rst; reset.mode = GPIO_MODE_OUTPUT;
                err = gpio_config(&reset);
                if(err != ESP_OK) break;
                reset_configured = true;
            }
            gpio_config_t input{};
            input.pin_bit_mask = (1ULL << board::pins::lora_busy) | (1ULL << board::pins::lora_dio1);
            input.mode = GPIO_MODE_INPUT; input.intr_type = GPIO_INTR_DISABLE;
            err = gpio_config(&input); if(err != ESP_OK) break;
            // Attempt disable during rollback even if enable readback fails.
            powered = true;
            err = axp2101::set_power(axp2101::Rail::lora, true); if(err != ESP_OK) break;
            delay_ms(20);
            err = xl9555::set_lora_antenna(false); if(err != ESP_OK) break;
            spi_device_interface_config_t spi{};
            spi.clock_speed_hz = spi_clock_hz; spi.mode = 0; spi.spics_io_num = -1; spi.queue_size = 1;
            err = spi_bus_add_device(board::spi_host(), &spi, &device); if(err != ESP_OK) break;
            delay_ms(10);
            err = gpio_set_level(board::pins::lora_rst, 1); if(err != ESP_OK) break;
            delay_ms(20);
            const uint8_t ver[] = {0x1d, 0x03, 0x20, 0, 0, 0, 0, 0, 0, 0}; uint8_t rx[10]{};
            err = transfer(ver, rx, sizeof(ver)); if(err != ESP_OK) break;
            if(memcmp(rx + 4, "SX126", 5) != 0){ err = ESP_ERR_INVALID_RESPONSE; break; }
            const uint8_t rc[] = {0x80, 0}, clear[] = {0x07, 0, 0}, tcxo[] = {0x97, 0x06, 0, 1, 0x40}, rf[] = {0x9d, 1};
            err = command(rc);
            if(err == ESP_OK) err = command(clear);
            if(err == ESP_OK) err = command(tcxo);
            if(err == ESP_OK) err = command(rf);
            if(err == ESP_OK) err = standby();
            if(err == ESP_OK) err = map_irq(0);
            if(err == ESP_OK) err = clear_irq(0xffff);
            if(err != ESP_OK) break;
            Status status{};
            err = read_status(status);
            if(err != ESP_OK) break;
            if(status.mode != 0x30 || status.device_errors || status.command_status == 0x06 || status.command_status == 0x08 || status.command_status == 0x0a){ err = ESP_ERR_INVALID_RESPONSE; break; }
            err = gpio_sleep_sel_dis(board::pins::lora_dio1); if(err != ESP_OK) break;
            err = gpio_wakeup_enable(board::pins::lora_dio1, GPIO_INTR_HIGH_LEVEL); if(err != ESP_OK) break;
            wake_enabled = true;
            err = esp_sleep_enable_gpio_wakeup(); if(err != ESP_OK) break;
            // Board owns the shared non-IRAM GPIO ISR service.
            err = gpio_set_intr_type(board::pins::lora_dio1, GPIO_INTR_HIGH_LEVEL);
            if(err == ESP_OK) err = gpio_isr_handler_add(board::pins::lora_dio1, irq_handler, nullptr);
            if(err != ESP_OK) break;
            handler_added = true;
            state.store(State::standby);
            ESP_LOGI(tag, "Initialized in standby, SPI %d Hz, device errors 0x%04X", spi_clock_hz, status.device_errors);
            return ESP_OK;
        }while(false);
        ESP_LOGE(tag, "Initialization failed: %s", esp_err_to_name(err));
        const auto cleanup = release_resources();
        if(cleanup != ESP_OK) ESP_LOGE(tag, "Rollback failed: %s", esp_err_to_name(cleanup));
        return err;
    }

    esp_err_t shutdown(){
        if(!owner.load()) return ESP_OK;
        if(!owned()) return ESP_ERR_INVALID_STATE;
        // Reset/power removal also terminates RF if SPI is faulty.
        return release_resources();
    }
    esp_err_t read_status(Status &status){
        if(!owned() || !device || state.load() == State::fault) return ESP_ERR_INVALID_STATE;
        uint8_t raw = 0;
        auto err = read_status_byte(raw);
        if(state.load() == State::receiving){
            if(err == ESP_OK && (raw & 0x70) != 0x50){
                // Confirm a mode mismatch before interrupting reception.
                for(unsigned attempt = 1; attempt <= read_attempts; ++attempt){
                    if(attempt == read_attempts){ err = ESP_ERR_INVALID_RESPONSE; break; }
                    vTaskDelay(1);
                    err = read_status_byte(raw);
                    if(err != ESP_OK || (raw & 0x70) == 0x50) break;
                }
            }
            if(err != ESP_OK){
                err = recover_rx(err, &raw);
                if(err != ESP_OK) return err;
            }
        }
        if(err != ESP_OK) return err;
        Status next{};
        next.raw = raw; next.mode = raw & 0x70; next.command_status = raw & 0x0e;
        const uint8_t errors[] = {0x17, 0, 0, 0};
        uint8_t data[4]{};
        for(unsigned attempt = 1; attempt <= read_attempts; ++attempt){
            err = transfer(errors, data, sizeof(errors));
            if(err == ESP_OK && valid_mode(data[1]) && !command_failed(data[1])) break;
            if(err == ESP_OK){
                err = ESP_ERR_INVALID_RESPONSE;
            }
            if(attempt < read_attempts) vTaskDelay(1);
        }
        if(err != ESP_OK) return err;
        next.device_errors = (uint16_t(data[2]) << 8) | data[3];
        next.busy = gpio_get_level(board::pins::lora_busy); next.dio1 = gpio_get_level(board::pins::lora_dio1);
        status = next; return ESP_OK;
    }

    esp_err_t configure(const Config &c){
        if(!owned() || !is_available() || state.load() == State::transmitting || state.load() == State::cad) return ESP_ERR_INVALID_STATE;
        uint8_t a=0,b=0,bw=0;
        if(!calibration(c.frequency_hz,a,b)) return ESP_ERR_NOT_SUPPORTED;
        switch(c.bandwidth_hz){ case 62500: bw=3; break; case 125000: bw=4; break; case 250000: bw=5; break; case 500000: bw=6; break; default: return ESP_ERR_INVALID_ARG; }
        if(c.spreading_factor < 5 || c.spreading_factor > 12 || c.coding_rate < 5 || c.coding_rate > 8 || c.preamble_symbols < 6 || c.tx_power_dbm < -9 || c.tx_power_dbm > 22) return ESP_ERR_INVALID_ARG;
        if(state.load() == State::receiving){ bool pending=false; auto err=pause_rx(pending); if(err!=ESP_OK) return fault(err); if(pending) return ESP_ERR_INVALID_STATE; }
        configured = false; state.store(State::standby);
        const uint32_t f = uint32_t((uint64_t(c.frequency_hz) << 25) / 32000000ULL);
        const uint64_t symbol_us = (uint64_t(1) << c.spreading_factor) * 1000000 / c.bandwidth_hz;
        const uint8_t image[] = {0x98,a,b}, type[] = {0x8a,1}, freq[] = {0x86,uint8_t(f>>24),uint8_t(f>>16),uint8_t(f>>8),uint8_t(f)};
        const uint8_t mod[] = {0x8b,c.spreading_factor,bw,uint8_t(c.coding_rate-4),uint8_t(symbol_us>=16000)};
        const uint8_t sync[] = {0x0d,0x07,0x40,uint8_t((c.sync_word&0xf0)|4),uint8_t((c.sync_word<<4)|4)};
        const uint8_t ocp[] = {0x0d,0x08,0xe7,0x38}, pa[] = {0x95,4,7,0,1}, power[] = {0x8e,uint8_t(c.tx_power_dbm),4}, base[] = {0x8f,0,0};
        auto err = standby();
        if(err==ESP_OK) err=command(image);
        if(err==ESP_OK) err=command(type);
        if(err==ESP_OK) err=command(freq);
        if(err==ESP_OK) err=command(mod);
        if(err==ESP_OK) err=command(sync);
        if(err==ESP_OK) err=command(ocp);
        if(err==ESP_OK) err=command(pa);
        if(err==ESP_OK) err=command(power);
        if(err==ESP_OK) err=command(base);
        if(err==ESP_OK) err=packet_length(255,c);
        if(err==ESP_OK) err=map_irq(normal_mask);
        if(err==ESP_OK) err=clear_irq(0xffff);
        if(err==ESP_OK) err=gpio_intr_enable(board::pins::lora_dio1);
        if(err!=ESP_OK) return fault(err);
        profile=c; configured=true;
        ESP_LOGI(tag,"Configured: %lu Hz, BW %lu, SF%u, CR 4/%u",static_cast<unsigned long>(c.frequency_hz),static_cast<unsigned long>(c.bandwidth_hz),c.spreading_factor,c.coding_rate);
        return ESP_OK;
    }
    esp_err_t start_receive(){
        if(!ready()) return ESP_ERR_INVALID_STATE;
        if(state.load()==State::receiving) return ESP_OK;
        if(state.load()!=State::standby) return ESP_ERR_INVALID_STATE;
        return resume_rx();
    }
    esp_err_t poll_receive(Packet &packet, bool &available){
        available=false;
        if(!ready() || state.load()!=State::receiving) return ESP_ERR_INVALID_STATE;
        if(!irq_pending()) return ESP_OK;
        uint16_t flags=0; auto err=get_irq(flags);
        if(err!=ESP_OK){ const auto recovery = recover_rx(err); return recovery == ESP_OK ? err : recovery; }
        if((flags & (tx_done | cad_done | cad_detected)) || (!(flags & rx_mask) && irq_pending())){
            const auto recovery = recover_rx(ESP_ERR_INVALID_RESPONSE);
            return recovery == ESP_OK ? ESP_ERR_INVALID_RESPONSE : recovery;
        }
        if(!(flags & rx_mask)){
            err=clear_irq(flags);
            if(err==ESP_OK) err=gpio_intr_enable(board::pins::lora_dio1);
            return err==ESP_OK ? ESP_OK : fault(err);
        }
        // Freeze packet buffer before reading; resume continuous RX afterwards.
        err=standby(); if(err!=ESP_OK) return fault(err);
        Packet next{};
        if(!(flags & (crc_error | header_error | timeout_irq))){
            // A terminal error can latch between the initial IRQ read and
            // standby. Recheck a candidate packet with RX now frozen, before
            // trusting its header or buffer. Initial errors stay rejected.
            err=get_irq(flags);
            if(err==ESP_OK && ((flags & (tx_done | cad_done | cad_detected)) || !(flags & rx_done)))
                err=ESP_ERR_INVALID_RESPONSE;
        }
        if(err==ESP_OK){
            if(flags & crc_error) err=ESP_ERR_INVALID_CRC;
            else if(flags & header_error) err=ESP_ERR_INVALID_RESPONSE;
            else if(flags & timeout_irq) err=ESP_ERR_TIMEOUT;
            else if(flags & rx_done) err=read_packet(next);
            else err=ESP_ERR_INVALID_RESPONSE;
        }
        const auto restore=resume_rx(); if(restore!=ESP_OK) return restore;
        if(err==ESP_OK && next.length){ packet=next; available=true; }
        return err;
    }
    esp_err_t channel_busy(bool &busy){
        busy=true;
        if(!ready() || state.load()!=State::receiving) return ESP_ERR_INVALID_STATE;
        // Starting values for SF7-12, not calibrated for every bandwidth.
        // Unsupported CAD profiles fail closed rather than transmitting blindly.
        if(profile.spreading_factor<7) return ESP_ERR_NOT_SUPPORTED;
        constexpr uint8_t peaks[] = {22,22,24,25,26,30};
        bool pending=false; auto err=pause_rx(pending); if(err!=ESP_OK) return fault(err); if(pending) return ESP_OK;
        state.store(State::cad);
        const uint8_t params[] = {0x88,1,peaks[profile.spreading_factor-7],10,0,0,0,0};
        const uint8_t run[] = {0xc5};
        err=map_irq(cad_done|cad_detected);
        if(err==ESP_OK) err=clear_irq(0xffff);
        if(err==ESP_OK) err=command(params);
        if(err==ESP_OK) err=gpio_intr_enable(board::pins::lora_dio1);
        if(err==ESP_OK) err=command(run);
        const int64_t symbol_us=((int64_t(1)<<profile.spreading_factor)*1000000+profile.bandwidth_hz-1)/profile.bandwidth_hz;
        const int64_t deadline=esp_timer_get_time()+4*symbol_us+100000;
        while(err==ESP_OK){
            uint16_t flags=0;
            err=get_irq(flags); if(err!=ESP_OK) break;
            if(flags&cad_done){ busy=(flags&cad_detected)!=0; break; }
            if(esp_timer_get_time()>=deadline){ err=ESP_ERR_TIMEOUT; break; }
            vTaskDelay(1);
        }
        const auto restore=resume_rx();
        if(restore!=ESP_OK){ busy=true; return restore; }
        if(err!=ESP_OK) busy=true;
        return err;
    }
    esp_err_t start_transmit(const uint8_t *data, size_t length, uint32_t timeout_ms){
        if(!ready() || state.load()!=State::receiving) return ESP_ERR_INVALID_STATE;
        if(!data || !length || length>255 || !timeout_ms || timeout_ms>60000) return ESP_ERR_INVALID_ARG;
        bool pending=false; auto err=pause_rx(pending); if(err!=ESP_OK) return fault(err); if(pending) return ESP_ERR_INVALID_STATE;
        err=clear_irq(0xffff);
        if(err==ESP_OK) err=packet_length(uint8_t(length),profile);
        uint8_t cmd[transfer_size]={0x0e,0}; memcpy(cmd+2,data,length);
        if(err==ESP_OK) err=transfer(cmd,nullptr,length+2);
        const uint32_t t=timeout_ms*64;
        const uint8_t tx[]={0x83,uint8_t(t>>16),uint8_t(t>>8),uint8_t(t)};
        if(err==ESP_OK) err=gpio_intr_enable(board::pins::lora_dio1);
        if(err==ESP_OK) err=command(tx);
        if(err!=ESP_OK){ const auto restore=resume_rx(); return restore==ESP_OK?err:restore; }
        tx_finished=false; tx_result=ESP_OK;
        tx_deadline=esp_timer_get_time()+int64_t(timeout_ms)*1000+100000;
        state.store(State::transmitting); return ESP_OK;
    }
    esp_err_t poll_transmit(bool &completed){
        completed=false;
        if(!ready() || state.load()!=State::transmitting) return ESP_ERR_INVALID_STATE;
        if(tx_finished){ completed=true; return tx_result; }
        if(!irq_pending() && esp_timer_get_time()<tx_deadline) return ESP_OK;
        uint16_t flags=0; auto err=get_irq(flags);
        if(err == ESP_ERR_INVALID_RESPONSE){
            // A radio timeout can leave the next SPI command in an invalid
            // status state. Stop RF with one STDBY_RC transition, without
            // clearing the latched IRQ. Keep strict validation on the reread.
            // This is a terminal recovery, never a retry of the RF transmission.
            ESP_LOGW(tag,"TX IRQ invalid response; trying STDBY_RC before reread");
            const uint8_t rc[] = {0x80, 0x00};
            auto recovery = command(rc);
            uint16_t recovered = 0;
            if(recovery == ESP_OK) recovery = get_irq(recovered);
            if(recovery == ESP_OK){
                // Only a validated timeout flag can resolve the original error.
                // Standby may have aborted TX; never report success or resume
                // waiting based on a missing or ambiguous terminal flag.
                if(recovered & timeout_irq){ flags = recovered; err = ESP_OK; }
            }else ESP_LOGW(tag,"TX IRQ standby/reread failed: %s",esp_err_to_name(recovery));
        }
        if(err!=ESP_OK){
            ESP_LOGW(tag,"TX IRQ read failed: %s",esp_err_to_name(err));
            tx_result=err;
        }else if(flags&timeout_irq){
            ESP_LOGW(tag,"TX hardware timeout IRQ (flags=0x%04X)",static_cast<unsigned>(flags));
            tx_result=ESP_ERR_TIMEOUT;
        }else if(flags&tx_done) tx_result=ESP_OK;
        else if(esp_timer_get_time()>=tx_deadline){
            ESP_LOGW(tag,"TX software deadline expired");
            tx_result=ESP_ERR_TIMEOUT;
        }
        else{
            err=clear_irq(flags);
            if(err==ESP_OK) err=gpio_intr_enable(board::pins::lora_dio1);
            if(err==ESP_OK) return ESP_OK;
            tx_result=err;
        }
        tx_finished=true; tx_deadline=-1; completed=true; return tx_result;
    }
    esp_err_t finish_transmit(){
        if(!ready() || state.load()!=State::transmitting || !tx_finished) return ESP_ERR_INVALID_STATE;
        tx_finished=false; tx_deadline=-1; return resume_rx();
    }
    esp_err_t abort_transmit(){
        if(!ready() || state.load()!=State::transmitting) return ESP_ERR_INVALID_STATE;
        tx_finished=false; tx_deadline=-1; return resume_rx();
    }
}
