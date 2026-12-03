# GPSService — position acquisition and cache

[Services](README.md) · [Header](../../services/GPSService/include/GPSService.h) · [MIA-M10Q](../hardware/MIA_M10Q.md)

Namespace `services::gps_service`. Main-owned policy; no additional worker. Saved MeshCore settings determine disabled/periodic/continuous application acquisition. Temporary one-shot and continuous UI requests are independent. TimeService may also hold a named GNSS request. Position sharing is separate from acquisition: GPS-selected sharing requires permission, applied policy match and eligible cache; never falls back to manual position.

```mermaid
flowchart TD
S["Saved MeshCore GPS policy"] --> C["GPSService"]
U["UI one-shot / continuous override"] --> C
C -->|Named request| G["GNSS worker"]
G -->|Snapshot| C
C --> P["Age / validity cache"]
P --> U
P -->|Eligible position only| M["MeshCore platform callback"]
```

Periodic acquisition releases on valid fix or 120 s timeout, then schedules next attempt. Continuous holds until disable/reconfiguration/fault. Continuous fault retry 300 s; release retry 5 s. Current receiver data freshness is 3 s. Periodic cache lifetime is two configured intervals (default interval when zero); continuous requires live fix. Preserve original timestamp and accuracy. Boot-local cache; no automatic RF send. Shutdown suspends ownership without changing saved/temporary intent; new one-shot/continuous requests are rejected while suspended. Runtime config mailbox may still accept configuration, without starting acquisition during the hold.

## API

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main before Startup; no initial receiver request. |
| `void loop()` | Main: mailbox, acquisition, cache and cleanup. |
| `void set_power_suspended(bool suspended)` | Main reversible shutdown interlock; preserve saved and temporary intent. |
| `esp_err_t configure(const Config &config)` | Task-safe latest-wins runtime config mailbox. Persistent settings through MeshCore, not this call. |
| `esp_err_t request_position()` | Task-safe coalesced one-shot even if configured disabled; reuse active acquisition. |
| `esp_err_t start_continuous()` | Task-safe idempotent temporary UI override, latest wins. |
| `esp_err_t stop_continuous()` | Release only temporary continuous override, not saved policy or TimeService request. |
| `Status get_status()` | Task-safe cache copy; position age/validity recalculated; no I/O. |

`default_interval_seconds=300`, `max_interval_seconds=86400`, `acquisition_timeout_seconds=120`, `continuous_fault_retry_seconds=300`, `cleanup_retry_seconds=5`.

`Config { bool enabled=false; uint32_t interval_seconds=default_interval_seconds; }`. Enabled with zero interval means continuous.

- `Mode`: disabled, periodic, continuous.
- `Phase`: disabled, waiting, acquiring, tracking, releasing.
- `PositionState`: unavailable, live, cached, stale.
- `FixType`: none=0, dead_reckoning=1, fix_2d=2, fix_3d=3, combined=4, time_only=5, unknown=255.
- `ReceiverState`: off, starting, acquiring, running, stopping, fault. All enum classes use `uint8_t`.

### Position

| Field(s) | Meaning |
| --- | --- |
| `state, fix, altitude_valid, satellites` | Eligibility, native fix classification, altitude validity, satellite count. |
| `latitude_e7, longitude_e7` | Degrees × 10^7. |
| `altitude_msl_mm, ground_speed_mm_s, heading_e5` | MSL altitude mm, ground speed mm/s, course degrees × 10^5. |
| `horizontal_accuracy_mm, vertical_accuracy_mm, speed_accuracy_mm_s, heading_accuracy_e5` | Estimated accuracy in corresponding native units. |
| `received_at_us, age_us` | Monotonic original receipt and current age; -1 unavailable. |
| `revision` | Position revision. |

### Status

| Field(s) | Meaning |
| --- | --- |
| `initialized, config, config_revision` | Applied service configuration, revision. |
| `mode, effective_mode, phase` | Saved-config mode, effective override mode and acquisition phase. |
| `owns_receiver, continuous_requested, position_requested` | This service ownership and temporary requests. |
| `next_acquisition_us, acquisition_deadline_us, next_release_retry_us, last_fix_us` | Absolute monotonic times; -1 unavailable. |
| `attempts, acquisitions_with_fix, acquisition_failures, timeouts, receiver_faults` | Acquisition counters. |
| `last_error, release_error` | Service/cleanup errors. |
| `receiver_state, powered, power_known, receiver_configured` | Receiver lifecycle and hardware validity. |
| `satellites_used, latest_fix, receiver_generation, active_consumers` | Driver metadata. |
| `receiver_error, receiver_cleanup_error` | Driver errors. |
| `position` | Position cache. |
| `status_revision, status_event_drops, fix_event_drops` | Snapshot revision/event counters. |

## Application example

```cpp
// Submit once on user action; do not request on every tick.
const auto accepted = services::gps_service::request_position();
// Later during a normal application tick:
const auto s = services::gps_service::get_status();
using PS = services::gps_service::PositionState;
if (s.position.state == PS::live || s.position.state == PS::cached) {
    const double lat = s.position.latitude_e7 / 1e7;
    const double lon = s.position.longitude_e7 / 1e7;
    // Present age/state as well as coordinates.
}
```

`GpsStatusChanged`, `GpsFixAcquired` and `GpsFixLost` are best-effort hints. No per-PVT event, no fabricated location. Keep existing application GPS default disabled. Detailed previous policy and position-sharing record: [legacy GPSService](../GPSService.md).
