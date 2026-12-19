#pragma once
#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>

namespace services::gps_service {
    constexpr uint32_t default_interval_seconds=300;
    constexpr uint32_t max_interval_seconds=86400;
    constexpr uint32_t default_timeout_seconds=300;
    constexpr uint32_t min_timeout_seconds=30;
    constexpr uint32_t max_timeout_seconds=900;
    constexpr uint32_t continuous_fault_retry_seconds=300;
    constexpr uint32_t cleanup_retry_seconds=5;

    // Enabled with interval zero means continuous acquisition. Configuration is
    // supplied by the Main Services bridge from persisted MeshCore preferences.
    struct Config {
        bool enabled=false;
        uint32_t interval_seconds=default_interval_seconds;
        uint32_t timeout_seconds=default_timeout_seconds;
        bool on_demand=false; // Keep engine powered; request UART output only when needed.
    };
    enum class Mode : uint8_t { disabled, periodic, continuous, on_demand };
    enum class Phase : uint8_t { disabled, waiting, acquiring, tracking, releasing };
    enum class PositionState : uint8_t { unavailable, live, cached, stale };
    enum class FixType : uint8_t { none=0, dead_reckoning=1, fix_2d=2, fix_3d=3, combined=4, time_only=5, unknown=255 };
    enum class ReceiverState : uint8_t { off, starting, acquiring, running, stopping, fault, standby };
    // Last valid observation. Native integer units, never a borrowed driver pointer.
    // Even stale observations retain their original timestamp and accuracy.
    struct Position {
        PositionState state=PositionState::unavailable;
        FixType fix=FixType::none;
        bool altitude_valid=false;
        uint8_t satellites=0;
        int32_t latitude_e7=0, longitude_e7=0;
        int32_t altitude_msl_mm=0, ground_speed_mm_s=0, heading_e5=0;
        uint32_t horizontal_accuracy_mm=0, vertical_accuracy_mm=0;
        uint32_t speed_accuracy_mm_s=0, heading_accuracy_e5=0;
        int64_t received_at_us=-1, age_us=-1;
        uint32_t revision=0;
    };
    constexpr size_t max_satellites = 64;
    struct Satellite {
        uint8_t gnss_id=0, sv_id=0, cn0_dbhz=0, quality=0;
        bool used=false;
    };
    struct Status {
        bool initialized=false;
        Config config{};
        Mode mode=Mode::disabled;
        Phase phase=Phase::disabled;
        bool owns_receiver=false; // only the GPSService request, not other consumers
        uint32_t config_revision=0;
        // Negative deadlines/timestamp mean unavailable. All times are monotonic us.
        int64_t next_acquisition_us=-1, acquisition_deadline_us=-1;
        int64_t next_release_retry_us=-1, last_fix_us=-1;
        // Latest GPSService receiver session. Retained until the next successful
        // receiver request; finish at first observed valid fix or release.
        // In On-demand mode, opening/closing UART windows never resets this time.
        int64_t acquisition_started_us=-1, acquisition_finished_us=-1;
        uint32_t acquisition_elapsed_seconds=0; // Recomputed by get_status().
        uint32_t attempts=0, acquisitions_with_fix=0, acquisition_failures=0;
        uint32_t timeouts=0, receiver_faults=0;
        esp_err_t last_error=ESP_OK, release_error=ESP_OK;
        Mode effective_mode=Mode::disabled;
        bool continuous_requested=false, position_requested=false;
        ReceiverState receiver_state=ReceiverState::off;
        bool powered=false, power_known=true, receiver_configured=false;
        bool receiver_streaming=false, live_view_requested=false;
        uint32_t wake_lead_ms=0; // Current RAM-only UART wake lead; 0 before service init.
        uint8_t satellites_used=0; // Existing NAV-PVT value.
        bool satellite_data_valid=false;
        uint8_t satellites_visible=0, satellites_received=0, satellites_tracked=0;
        uint8_t satellites_used_nav_sat=0, satellite_count=0;
        uint32_t satellite_epoch_ms=0;
        int64_t satellite_received_at_us=-1;
        Satellite satellites[max_satellites]{};
        FixType latest_fix=FixType::none;
        uint32_t receiver_generation=0;
        uint8_t active_consumers=0;
        esp_err_t receiver_error=ESP_OK, receiver_cleanup_error=ESP_OK;
        Position position{};
        uint32_t status_revision=0, status_event_drops=0, fix_event_drops=0;
    };
    // Main-only, initialized before Startup release. No receiver request in init().
    void init();
    void loop();
    // Main-only reversible shutdown interlock. Preserve saved configuration and
    // temporary acquisition intent, release only this service's GPS ownership.
    void set_power_suspended(bool suspended);
    // Task-safe latest-wins mailbox. Success means queued, not applied. The applied
    // config/revision is visible via get_status(). No hardware call on submission.
    // Runtime-only submission; for persistent changes use MeshCore settings.
    // Normal UI acquisition uses the temporary requests below.
    // Valid after init(); physical acquisition waits for Startup readiness. Not ISR-safe.
    esp_err_t configure(const Config &config);
    // Coalesced one-shot request, including when configured acquisition is disabled.
    // Reuses a current acquisition; continuous mode needs no extra one-shot.
    esp_err_t request_position();
    // One temporary UI continuous request, independent of configured acquisition.
    // Both calls are idempotent and latest-wins; stop releases only this override.
    esp_err_t start_continuous();
    esp_err_t stop_continuous();
    // Task-safe screen visibility mailbox. Only affects saved On-demand mode.
    esp_err_t set_live_view(bool visible);
    // Task-safe copy. Position age/validity and acquisition elapsed time
    // re-evaluated at read time. Other
    // fields are the last Main publication. No hardware I/O; not ISR-safe.
    Status get_status();
}
