#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace hardware::gps {
    constexpr size_t max_consumers = 8;
    constexpr size_t max_consumer_name = 31;
    constexpr int64_t freshness_us = 3000000;

    enum class State : uint8_t { off, starting, acquiring, running, stopping, fault, standby };
    enum class FixType : uint8_t { none=0, dead_reckoning=1, fix_2d=2, fix_3d=3, combined=4, time_only=5, unknown=255 };

    // Last valid position; current is cleared on invalid PVT, timeout or stop.
    // All measurements use UBX native units; heading is course over ground, not compass heading.
    struct Position {
        bool available = false;
        bool current = false;
        bool altitude_valid = false;
        FixType fix = FixType::none;
        uint8_t satellites = 0;
        int32_t latitude_e7 = 0, longitude_e7 = 0;
        int32_t altitude_msl_mm = 0, ground_speed_mm_s = 0, heading_e5 = 0;
        uint32_t horizontal_accuracy_mm = 0, vertical_accuracy_mm = 0;
        uint32_t speed_accuracy_mm_s = 0, heading_accuracy_e5 = 0;
        int64_t received_at_us = 0;
    };

    // Last valid UTC observation, independent of position. UTC epoch plus normalized
    // positive fractional nanoseconds; received_at_us is local monotonic frame completion,
    // not the exact GNSS epoch or PPS timestamp. Accuracy is the receiver estimate only.
    struct Utc {
        bool available = false;
        bool current = false;
        bool confirmation_available = false;
        bool confirmed_date = false, confirmed_time = false;
        uint32_t unix_seconds = 0, nanoseconds = 0, accuracy_ns = 0;
        int64_t received_at_us = 0;
    };

    constexpr size_t max_satellites = 64;
    struct Satellite {
        uint8_t gnss_id=0, sv_id=0, cn0_dbhz=0, quality=0;
        bool used=false;
    };
    // Current NAV-SAT observation, independent of NAV-PVT position validity.
    struct SatelliteStatus {
        bool valid=false;
        uint8_t visible=0, received=0, tracked=0, used=0, count=0;
        uint32_t epoch_ms=0;
        int64_t received_at_us=-1;
        Satellite entries[max_satellites]{};
    };
    struct Snapshot {
        State state = State::off;
        esp_err_t last_error = ESP_OK;
        esp_err_t cleanup_error = ESP_OK;
        size_t active_consumers = 0;
        uint32_t generation = 0;
        bool powered = false;       // Successful PMU enable, cleared on successful disable.
        bool power_known = true;    // False after a failed PMU operation.
        bool uart_active = false;
        bool sleep_guard_active = false; // Held during UART transactions or guarded streaming windows.
        bool configured = false;   // CFG-VALSET ACK received in this session.
        bool streaming = false;    // Acknowledged automatic navigation output enabled.
        uint32_t wake_lead_ms = 50; // Boot-local learned UART wake lead; retained across sessions.
        FixType latest_fix = FixType::none;
        uint8_t satellites_used = 0;
        uint32_t navigation_epoch_ms = 0;
        int64_t last_pvt_us = 0;
        uint32_t pvt_frames = 0, checksum_errors = 0, oversize_frames = 0, uart_errors = 0;
        uint32_t configuration_attempts = 0;
        Position position{};
        Utc utc{};
        SatelliteStatus satellites{};
    };

    // Task-context only, after Startup readiness. Names are copied. The first request
    // creates a worker; ESP_OK means ownership accepted, not a configured receiver/fix.
    // A worker startup/communication fault is reported in get_snapshot(); the caller
    // must release its ownership even after an asynchronous failure.
    // Duplicate request and unmatched release return ESP_ERR_INVALID_STATE.
    esp_err_t request(const char *consumer, bool streaming=true);
    // Change only this owner's UART output demand, without power cycling.
    esp_err_t set_streaming(const char *consumer, bool streaming);
    // Last release waits for worker shutdown (bounded); on cleanup failure/timeout the
    // final ownership is retained so the same caller can retry. Never call from an ISR
    // or an EventBus callback. A non-last release never stops the receiver.
    esp_err_t release(const char *consumer);
    bool has_request(const char *consumer);
    // Thread-safe cached copy, no UART/I2C access; current flags also checked for age.
    // Main is signalled by Scheduler on new PVT/state. No periodic EventBus broadcasts.
    Snapshot get_snapshot();
}
