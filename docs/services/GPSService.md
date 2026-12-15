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

Periodic acquisition releases on valid fix or configured timeout (default 300 s, range 30–900 s), then schedules next attempt. Continuous holds until disable/reconfiguration/fault. Continuous fault retry 300 s; release retry 5 s. Current receiver data freshness is 3 s. Periodic cache lifetime is two configured intervals (default interval when zero); continuous requires live fix. Preserve original timestamp and accuracy. Boot-local cache; no automatic RF send. Shutdown suspends ownership without changing saved/temporary intent; new one-shot/continuous requests are rejected while suspended. Runtime config mailbox may still accept configuration, without starting acquisition during the hold.

## Authenticated local companion CLI (Stage 10.4)

These commands use the existing owner-to-Main platform bridge; they do not call the GNSS driver from the companion task. Replies describing queued work acknowledge admission, not a completed fix or clock correction. Remote RF CLI remains restricted, including read-only GPS status/fix, and does not receive these callbacks. Reading a fix on the authenticated local phone does not enable position sharing, change source or emit an RF packet.

| Command | Behavior |
| --- | --- |
| `gps` | Saved on/off and period, applied service phase, receiver power/consumer count, fix state/age, temporary request and pending-config indication. The receiver can be on with configured position acquisition off because TimeService owns a separate request. |
| `gps fix` | Current live or eligible cached coordinates (six decimal places), satellite count and cached age. No valid fix: report phase or stale age without stale coordinates. Local inspection is independent of sharing permission. |
| `gps once` | Coalesced one-shot position acquisition, including when configured off. Does not change saved settings; returns `OK - position acquisition queued`. Uses the configured acquisition timeout. |
| `gps once -s` | Queue position acquisition and independent TimeService sync. Existing named receiver ownership is shared. If only position is admitted, report partial admission explicitly. |
| `gps sync` | Queue independent TimeService GPS synchronization. Does not change saved position acquisition or sharing. |
| `gps period` | Read saved interval in seconds (`0 (continuous)` for zero). |
| `gps period <duration>` | Strict unsigned decimal seconds or suffix `s`, `m`, `h`, `d`, up to 86,400 seconds inclusive. Set interval and enable saved acquisition in one existing owner settings operation. Zero enables continuous mode. Examples: `gps period 5m`, `gps period 1h`, `gps period 1d`. |
| `gps timeout` | Read saved acquisition timeout in seconds. |
| `gps timeout <duration>` | Set timeout in seconds or with duration suffix, range 30–900 s; e.g. `gps timeout 5m`. Does not enable GPS or change its interval. Applies to periodic and one-shot acquisition only. |
| `gps on` / `gps off` | Existing saved acquisition toggle; temporary UI/one-shot and independent time ownership remain separate. |
| `get gps`, `get gps.interval`, `set gps.interval <seconds>` | Existing aliases retained. The legacy interval setter still accepts decimal seconds only and does not enable acquisition. |

Settings use the existing dirty-save lifecycle. Smartphone v14 custom variables `gps`, `gps_interval`, `gps_source` and the older source-selection alias are unchanged; the v14 wire layout is unchanged. Local settings format v6 appends the timeout; v1–v5 files load with the 300 s default. Files saved in v6 are not readable by older firmware. Local replies retain the existing optional three-byte CLI prefix. `gps once`, `gps once -s` and `gps sync` use the existing shutdown-aware mailboxes; no extra worker, polling or periodic RF transmission.

### Position protection and upstream comparison

The native UBX NAV-PVT decoder already checks the position fix type, `gnssFixOK`, `invalidLlh`, coordinate bounds and frame checksum/length. Stage 10.4 additionally rechecks fix type and coordinate bounds at the GPSService snapshot boundary, along with existing running/configured/current and monotonic freshness checks. An invalid observation does not overwrite the retained fix or complete a position acquisition. The original periodic cache expiry and independent sharing/source gates remain unchanged.

Upstream v1.19.0 `GpsGuard.h` is optional (`GPS_GUARD`). Its reference fence, HDOP/satellite thresholds, stable-fix count and jump-speed policy are not silently enabled on this mobile watch. They require a separate mobile-appropriate policy and hardware validation. These native validity checks are not a complete anti-spoofing guard. See [TimeService](TimeService.md) and the [Stage 10 handover](https://github.com/zebbel/meshcoreWatchUltraV2/blob/78129ddf770861697f8d8234c309270e7ace37af/MESHCORE_V1_19_UPDATE_HANDOVER.md) for the corresponding time-policy decision. `gps guard`, `gps fence`, `gps ref`, configurable `gps firstfix`, `gps fix_stats` and `gps diag` are outside the approved increment; the local `gps timeout` setting is independent of those upstream guard features.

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

`default_interval_seconds=300`, `max_interval_seconds=86400`, `default_timeout_seconds=300`, `min_timeout_seconds=30`, `max_timeout_seconds=900`, `continuous_fault_retry_seconds=300`, `cleanup_retry_seconds=5`.

`Config { bool enabled=false; uint32_t interval_seconds=default_interval_seconds; uint32_t timeout_seconds=default_timeout_seconds; }`. Enabled with zero interval means continuous. Timeout-only changes update an active periodic deadline from its original start without restarting the receiver; continuous mode has no deadline.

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
| `acquisition_started_us, acquisition_finished_us, acquisition_elapsed_seconds` | Latest successful receiver request to first accepted fix or termination; monotonic seconds computed by `get_status()`, retained until the next successful receiver request. Start -1 means no acquisition yet; finish -1 means still acquiring when start is valid. Independent of satellite message validity. No additional event or timer. |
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

## Elapsed acquisition time in UI

```cpp
const auto gps = services::gps_service::get_status();
// Before the first acquisition, display an unavailable marker.
if(gps.acquisition_started_us >= 0){
    const uint32_t elapsed = gps.acquisition_elapsed_seconds;
    // Display elapsed seconds using the application UI helper.
}
```

The value is updated at read time even without satellite data. Refresh on existing GPS events or a display-awake screen timer if a regular one-second update is desired before the first NAV-SAT message. It freezes at the first accepted position fix (including in continuous mode), or at cancellation, timeout or receiver fault. It describes GPSService ownership, not a TimeService-only request.

## Live satellite diagnostics

`get_status()` exposes `satellite_data_valid`, `satellites_visible`, `satellites_received`, `satellites_tracked`, `satellites_used_nav_sat`, `satellite_count`, `satellite_epoch_ms`, `satellite_received_at_us` and `satellites[]`. The original `satellites_used` remains the NAV-PVT value. Use `satellite_count` as the array bound (maximum 64); visible may exceed it. Each entry contains `gnss_id`, `sv_id`, `cn0_dbhz`, `quality` and `used`. Data is independent of position and is cleared on expiry (3 seconds) or receiver shutdown. A valid zero count differs from unavailable data. Existing `GpsStatusChanged` hints are emitted for new satellite observations and expiry; consumers read the latest snapshot. For a live diagnostics page use the existing temporary continuous request and release it on exit; periodic mode can switch the receiver off after acquiring a fix. No acquisition or power policy is changed.
