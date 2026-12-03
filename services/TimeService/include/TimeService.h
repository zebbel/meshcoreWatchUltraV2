#pragma once
#include "esp_err.h"
#include <stdint.h>
namespace services::time_service {
    enum class Source : uint8_t { none, rtc, gps, smartphone };
    struct Status {
        bool valid=false, rtc_available=false, rtc_valid=false, gps_sync_active=false;
        bool rtc_write_pending=false;
        Source source=Source::none;
        uint32_t last_sync_utc=0, last_external_sync_utc=0;
        int64_t last_correction_us=0, next_rtc_check_us=0, next_sync_us=0, acquisition_deadline_us=0;
        uint32_t acquisition_timeout_s=60, consecutive_failures=0, external_updates=0, attempts=0;
        esp_err_t last_error=ESP_OK, rtc_error=ESP_OK, gps_error=ESP_OK;
    };
    // Main-only startup and loop; no hardware polling outside scheduled checks.
    void init();
    void loop();
    // Main-only reversible shutdown interlock; release only TimeService GPS
    // ownership, preserve pending synchronization and RTC policy for recovery.
    void set_power_suspended(bool suspended);
    // Task-safe cached status; UTC reads use the native system clock.
    Status get_status();
    bool is_valid();
    esp_err_t read_utc(uint32_t &seconds);
    uint32_t now_utc(); // zero if invalid
    // Task-safe mailbox commands, processed by Main. Success means queued, not applied.
    esp_err_t request_sync();
    // Caller must authenticate/authorize phone before submitting. Latest queued update wins.
    esp_err_t synchronize_from_phone(uint32_t unix_seconds);
}
