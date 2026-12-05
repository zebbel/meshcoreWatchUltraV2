#pragma once

#include "esp_err.h"
#include <stdint.h>

namespace hardware::bhi260ap {
    enum class Feature : uint8_t {
        wrist, step_counter, activity, stationary, significant_motion,
        orientation, accelerometer, gyroscope
    };
    using FeatureMask = uint16_t;
    constexpr FeatureMask bit(Feature f){
        return static_cast<unsigned>(f) < 8 ? static_cast<FeatureMask>(1U << static_cast<unsigned>(f)) : 0;
    }
    constexpr FeatureMask default_features = bit(Feature::wrist) | bit(Feature::step_counter);
    enum class State : uint8_t { uninitialized, off, starting, ready, fault };
    enum class Orientation : uint8_t { portrait, landscape_left, portrait_inverted, landscape_right };
    enum class SampleState : uint8_t { idle, pending, received, timeout, cancelled, unsupported, failed };
    enum Activity : uint8_t {
        still = 1U << 0, walking = 1U << 1, running = 1U << 2,
        bicycle = 1U << 3, vehicle = 1U << 4, tilting = 1U << 5, vehicle_still = 1U << 6
    };
    struct VectorSample {
        SampleState state = SampleState::idle;
        int16_t x = 0, y = 0, z = 0; // Corrected signed Bosch counts, not SI units.
        uint16_t range = 0; // Reported full-scale range (accelerometer g, gyro degrees/s).
        uint32_t sequence = 0;
        int64_t observed_at_us = 0; // Host receipt time, not sensor measurement time.
    };
    struct Status {
        State state = State::uninitialized;
        FeatureMask requested = default_features, active = 0, supported = 0;
        bool capabilities_known = false;
        bool rail_known = false, rail_on = false;
        uint8_t product_id = 0, chip_id = 0;
        uint16_t kernel_version = 0;
        uint32_t generation = 0, revision = 0, dropped_events = 0;
        esp_err_t last_error = ESP_OK, transport_error = ESP_OK;
        int8_t bosch_error = 0;
        uint32_t wrist_sequence = 0, stationary_sequence = 0, significant_sequence = 0;
        int64_t wrist_at_us = 0, stationary_at_us = 0, significant_at_us = 0;
        bool steps_valid = false;
        uint32_t steps = 0, step_epoch = 0;
        int64_t steps_observed_at_us = 0;
        uint8_t activity_active = 0, activity_known = 0;
        uint16_t activity_last_flags = 0;
        int64_t activity_observed_at_us = 0;
        bool orientation_valid = false;
        Orientation orientation = Orientation::portrait;
        int64_t orientation_observed_at_us = 0;
        VectorSample accelerometer{}, gyroscope{};
        uint32_t fifo_overflows = 0, malformed_reports = 0;
        uint32_t refresh_completed = 0;
        int64_t refreshed_at_us = 0;
        esp_err_t refresh_error = ESP_OK;
    };

    // Main-only startup and loop. Initialization queues default features;
    // firmware upload and discovery advance on subsequent scheduler passes.
    esp_err_t init();
    void loop();
    // Thread-safe, latest-wins requests. True means accepted, not applied.
    // For accelerometer/gyroscope, true requests ONE sample (auto-disables);
    // repeated true while pending is idempotent, false cancels.
    bool request_enabled(Feature feature, bool enabled);
    // Explicit, asynchronous FIFO read; no idle periodic sampling. Cached
    // on-change samples may remain unchanged. Observe refresh_completed.
    bool request_refresh();
    // Retry an optional hardware fault; does not change requested features.
    bool request_retry();
    Status get_status();

    // Boot-local diagnostic counters, modulo 2^32. Main-only snapshot.
    // FIFO callbacks count only registered vendor parse callbacks, not raw bytes.
    // Drain classes describe observed wake/nonwake callbacks, not wake causes.
    struct FifoDiagnostics {
        uint32_t irq_callbacks = 0;
        uint32_t drain_calls = 0;
        uint32_t drain_failures = 0;
        uint32_t wake_callbacks = 0;
        uint32_t nonwake_callbacks = 0;
        uint32_t status_callbacks = 0;
        uint32_t other_callbacks = 0;
        uint32_t wake_only_drains = 0;
        uint32_t nonwake_only_drains = 0;
        uint32_t mixed_drains = 0;
        uint32_t other_or_empty_drains = 0;
        uint32_t wrist_reports = 0;
        uint32_t step_reports = 0;
    };
    FifoDiagnostics get_fifo_diagnostics();
}
