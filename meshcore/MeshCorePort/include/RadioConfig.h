#pragma once
#include "esp_err.h"
#include <stdint.h>

namespace meshcore {
    enum class RadioState : uint8_t { off, receiving, transmitting, fault };
    enum class RadioOperation : uint8_t { none, configure, start, stop, restart };
    enum class TxResult : uint8_t { none, pending, success, failed, timeout, aborted };
    // Frequency 0 means no profile selected. CR is the denominator (5..8).
    // MeshCore preamble is derived from SF (32 for 7/8, 16 for 9..12).
    struct RadioConfig {
        uint32_t frequency_hz = 0;
        uint32_t bandwidth_hz = 62500;
        uint8_t spreading_factor = 8;
        uint8_t coding_rate = 8;
        int8_t tx_power_dbm = 10;
    };
    struct RadioStatus {
        RadioState state = RadioState::off;
        bool available = false, profile_selected = false, configured = false;
        RadioConfig selected{}, applied{};
        uint16_t preamble_symbols = 0;
        bool signal_valid = false;
        float last_rssi_dbm = 0, last_snr_db = 0;
        uint32_t packets_received = 0, packets_transmitted = 0;
        // Calculated airtime of completed packets only, not measured RF occupancy.
        uint64_t rx_airtime_ms = 0, tx_airtime_ms = 0;
        uint32_t receive_errors = 0, transmit_errors = 0, transmit_timeouts = 0;
        uint32_t transmit_aborted = 0, cad_scans = 0, cad_busy = 0, cad_errors = 0;
        TxResult last_tx_result = TxResult::none;
        esp_err_t last_error = ESP_OK, cleanup_error = ESP_OK;
        // Last executed lifecycle operation, distinct from queue acceptance.
        uint32_t operation_revision = 0;
        RadioOperation last_operation = RadioOperation::none;
        esp_err_t operation_result = ESP_OK;
    };
}
