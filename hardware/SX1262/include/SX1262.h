#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace hardware::sx1262 {
    enum class State : uint8_t { off, standby, receiving, transmitting, cad, fault };
    struct Config {
        uint32_t frequency_hz = 0;
        uint32_t bandwidth_hz = 250000;
        uint8_t spreading_factor = 11;
        uint8_t coding_rate = 5;
        uint8_t sync_word = 0x12;
        uint16_t preamble_symbols = 8;
        int8_t tx_power_dbm = 10;
        bool crc_enabled = true;
    };
    struct Packet {
        uint8_t data[255] = {};
        uint8_t length = 0;
        float rssi_dbm = 0;
        float snr_db = 0;
    };
    struct Status {
        uint8_t raw = 0;
        uint8_t mode = 0;
        uint8_t command_status = 0;
        uint16_t device_errors = 0;
        bool busy = false;
        bool dio1 = false;
    };

    // No EventBus events. RX, TX and CAD results are consumed by the radio owner.
    // All operations except atomic state getters belong to the single calling task.
    // init binds the calling task until shutdown; never call concurrently.
    // Optional ISR-safe wake callback replaces the default task notification.
    // The callback must not perform SPI, log, allocate or publish events.
    using IrqWake = void (*)();
    esp_err_t init(IrqWake wake = nullptr);
    esp_err_t shutdown();
    bool is_available();
    State get_state();
    esp_err_t configure(const Config &config);
    // May restart RX after persistent inconsistent status; owner only.
    esp_err_t read_status(Status &status);
    esp_err_t start_receive();
    esp_err_t poll_receive(Packet &packet, bool &available);
    // Fail closed; bounded synchronous CAD in owner task, restores RX.
    esp_err_t channel_busy(bool &busy);
    esp_err_t start_transmit(const uint8_t *data, size_t length, uint32_t timeout_ms = 10000);
    // completed is true for terminal success OR failure. Always finish or abort.
    esp_err_t poll_transmit(bool &completed);
    esp_err_t finish_transmit();
    esp_err_t abort_transmit();
    // Owner checks level before blocking; TX deadline is absolute esp_timer time.
    bool irq_pending();
    int64_t transmit_deadline_us(); // -1 when no pending TX deadline
}
