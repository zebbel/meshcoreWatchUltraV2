# GPSService — position acquisition and cache

[Services](README.md) · [Header](../../services/GPSService/include/GPSService.h) · [MIA-M10Q](../hardware/MIA_M10Q.md)

Namespace `services::gps_service`. Main-owned policy; no additional worker. Saved MeshCore settings determine disabled/periodic/continuous/on-demand application acquisition. Temporary one-shot and continuous UI requests are independent. TimeService may also hold a named GNSS request. Position sharing is separate from acquisition: GPS-selected RF sharing requires permission, applied policy match and eligible cache; never falls back to manual position. Authenticated Bluetooth self-telemetry reads the actual GPS cache independently of advert/source preferences, with the same cache and fix validation. Authenticated Bluetooth SELF_INFO reads the selected position source independently of sharing: saved manual coordinates or eligible GPS position, including 2D fixes, without falling back between sources.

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

Periodic acquisition releases on valid fix or configured timeout (default 300 s, range 30–900 s), then schedules next attempt. Continuous holds until disable/reconfiguration/fault. Continuous fault retry 300 s; release retry 5 s. Current receiver data freshness is 3 s. On-demand keeps the receiver powered but switches UART output on only for an awake GPS view, a one-shot request, or independent TimeService acquisition. The On-demand cache is eligible for less than 3 s; otherwise position requests queue a refresh without blocking MeshCore. Periodic cache lifetime is two configured intervals (default interval when zero); continuous requires live fix. Preserve original timestamp and accuracy. Boot-local cache; no automatic RF send. Shutdown suspends ownership without changing saved/temporary intent; new one-shot/continuous requests are rejected while suspended. Runtime config mailbox may still accept configuration, without starting acquisition during the hold.

## Authenticated local companion CLI (Stage 10.4)

These commands use the existing owner-to-Main platform bridge; they do not call the GNSS driver from the companion task. Replies describing queued work acknowledge admission, not a completed fix or clock correction. Remote RF CLI remains restricted, including read-only GPS status/fix, and does not receive these callbacks. Reading a fix on the authenticated local phone does not enable position sharing, change source or emit an RF packet.

| Command | Behavior |
| --- | --- |
| `gps` | Saved on/off and period, applied service phase, receiver power/consumer count, fix state/age, temporary request and pending-config indication. The receiver can be on with configured position acquisition off because TimeService owns a separate request. |
| `gps mode` | Read saved acquisition mode, independent of on/off. |
| `gps mode on-demand` / `gps mode continuous` / `gps mode periodic` | Select and enable saved mode. Periodic restores the saved nonzero interval (default 300 s if currently zero). |
| `gps fix` | Current live or eligible cached coordinates (six decimal places), satellite count and cached age. No valid fix: report phase or stale age without stale coordinates. In On-demand mode queue a refresh and immediately return without coordinates. Local inspection is independent of sharing permission. |
| `gps once` | Coalesced one-shot position acquisition, including when configured off. Does not change saved settings; returns `OK - position acquisition queued`. Uses the configured acquisition timeout. |
| `gps once -s` | Queue position acquisition and independent TimeService sync. Existing named receiver ownership is shared. If only position is admitted, report partial admission explicitly. |
| `gps sync` | Queue independent TimeService GPS synchronization. Does not change saved position acquisition or sharing. |
| `gps period` | Read saved interval in seconds (`0 (continuous)` for zero). |
| `gps period <duration>` | Strict unsigned decimal seconds or suffix `s`, `m`, `h`, `d`, up to 86,400 seconds inclusive. Set interval and enable saved acquisition in one existing owner settings operation. Setting a period exits On-demand; zero enables continuous mode. Examples: `gps period 5m`, `gps period 1h`, `gps period 1d`. |
| `gps timeout` | Read saved acquisition timeout in seconds. |
| `gps timeout <duration>` | Set timeout in seconds or with duration suffix, range 30–900 s; e.g. `gps timeout 5m`. Does not enable GPS or change its interval. Applies to periodic and one-shot acquisition only. |
| `gps on` / `gps off` | Existing saved acquisition toggle; temporary UI/one-shot and independent time ownership remain separate. |
| `get gps`, `get gps.interval`, `set gps.interval <seconds>` | Existing aliases retained. The legacy interval setter still accepts decimal seconds only and does not enable acquisition. |

Settings use the existing dirty-save lifecycle. Smartphone v14 custom variables `gps`, `gps_interval`, `gps_source` and the older source-selection alias are unchanged; the v14 wire layout is unchanged. Local settings format v7 appends the Boolean On-demand selection; v1–v6 load with it disabled, and v1–v5 load with the 300 s timeout default. Files saved in v7 are not readable by older firmware. Back up `settings.bin` before upgrading if you may downgrade. The phone v14 period setter explicitly selects ordinary periodic/continuous mode; the wire format has no On-demand selector. Local replies retain the existing optional three-byte CLI prefix. `gps once`, `gps once -s` and `gps sync` use the existing shutdown-aware mailboxes; no extra worker, polling or periodic RF transmission.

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
| `esp_err_t set_live_view(bool visible)` | Task-safe awake GPS screen visibility mailbox, controls UART stream in On-demand only. |
| `Status get_status()` | Task-safe cache copy; position age/validity recalculated; no I/O. |

`default_interval_seconds=300`, `max_interval_seconds=86400`, `default_timeout_seconds=300`, `min_timeout_seconds=30`, `max_timeout_seconds=900`, `continuous_fault_retry_seconds=300`, `cleanup_retry_seconds=5`.

`Config { bool enabled=false; uint32_t interval_seconds=default_interval_seconds; uint32_t timeout_seconds=default_timeout_seconds; bool on_demand=false; }`. Enabled with `on_demand=true` selects On-demand regardless of interval; otherwise zero interval means continuous. Timeout-only changes update an active periodic deadline from its original start without restarting the receiver; continuous mode has no deadline.

- `Mode`: disabled, periodic, continuous, on_demand.
- `Phase`: disabled, waiting, acquiring, tracking, releasing.
- `PositionState`: unavailable, live, cached, stale.
- `FixType`: none=0, dead_reckoning=1, fix_2d=2, fix_3d=3, combined=4, time_only=5, unknown=255.
- `ReceiverState`: off, starting, acquiring, running, stopping, fault, standby. All enum classes use `uint8_t`.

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
| `acquisition_started_us, acquisition_finished_us, acquisition_elapsed_seconds` | Latest successful GPSService receiver request to first observed valid fix or service release/fault; monotonic seconds computed by `get_status()`, retained until the next receiver request. On-demand UART windows and one-shot timeouts do not reset or stop this timer. Start -1 means no acquisition yet; finish -1 means still acquiring when start is valid. Independent of satellite message validity. No additional event or timer. |
| `attempts, acquisitions_with_fix, acquisition_failures, timeouts, receiver_faults` | Acquisition counters. |
| `last_error, release_error` | Service/cleanup errors. |
| `receiver_state, powered, power_known, receiver_configured` | Receiver lifecycle and hardware validity. |
| `receiver_streaming, live_view_requested` | Stream configured by any owner, and awake GPS view request. `powered=true` with `receiver_streaming=false` is normal idle On-demand operation. |
| `wake_lead_ms` | Latest effective RAM-only GPS UART wake lead (starts at 50 ms; increments by 10 ms on timing loss to 600 ms; retained while GPS waits/off). 0 before initialization. |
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

The value is updated at read time even without satellite data. Refresh on existing GPS events or a display-awake screen timer if a regular one-second update is desired before the first NAV-SAT message. It freezes at the first observed valid position fix or at receiver release/fault, including periodic timeout. In On-demand mode the receiver request starts the timer even while UART is quiet; opening, closing and reopening the GPS screen, one-shot refreshes and their timeouts do not reset or freeze it. An independent TimeService stream can supply the first observed fix. Elapsed time in On-demand measures GPSService ownership until the first observed fix, not the receiver’s internal time-to-first-fix (the chip may have acquired its fix earlier while UART output was quiet). There is no additional task, timer or periodic wake.

## Live satellite diagnostics

`get_status()` exposes `satellite_data_valid`, `satellites_visible`, `satellites_received`, `satellites_tracked`, `satellites_used_nav_sat`, `satellite_count`, `satellite_epoch_ms`, `satellite_received_at_us` and `satellites[]`. The original `satellites_used` remains the NAV-PVT value. Use `satellite_count` as the array bound (maximum 64); visible may exceed it. Each entry contains `gnss_id`, `sv_id`, `cn0_dbhz`, `quality` and `used`. Data is independent of position and is cleared on expiry (3 seconds) or receiver shutdown. A valid zero count differs from unavailable data. Existing `GpsStatusChanged` hints are emitted for new satellite observations and expiry; consumers read the latest snapshot. For a live diagnostics page use the existing temporary continuous request and release it on exit; periodic mode can switch the receiver off after acquiring a fix. No acquisition or power policy is changed.

## Adaptive UART wake lead in UI

```cpp
const auto gps = services::gps_service::get_status();
const uint32_t lead_ms = gps.wake_lead_ms;
```

The driver owns the adaptive value. GPSService publishes it via the existing
`GpsStatusChanged` hint when it changes, even without a position fix. Read it
on screen entry/wake and on that event. The value also remains available while
GPS is waiting or off; no application setting, CLI command or NVS write is added.

## Selecting saved On-demand from the UI

```cpp
#include "MeshCoreApp.h"

meshcore::NodeSettings settings;
if (meshcore::get_settings(settings)) {
    settings.gps_enabled = true;
    settings.gps_on_demand = true;
    // Preserve the saved periodic interval and all other settings.
    const auto err = meshcore::set_settings(settings);
    // Handle err and refresh when the new policy is applied.
}
```

Use `set_live_view(true)` on GPS screen entry while awake and on wake; call `set_live_view(false)` on sleep and exit. It does not enable GPS or change saved mode. The existing temporary continuous override remains independent. Use `receiver_streaming`, `powered`, `receiver_state`, `wake_lead_ms`, and position/satellite validity to distinguish quiet operation from live observations. Satellite data is unavailable while quiet; a retained position is not a new fix. A one-shot ends on an eligible fix or timeout even with the screen off. MeshCore responses, including authenticated Bluetooth self-telemetry, are never delayed and no additional response is generated after the refresh; the next request can use the cache only if still fresh. Self-telemetry does not require RF position sharing or the GPS advert source. Cayenne LPP GPS requires a valid altitude (3D/combined fix), so a 2D position alone is not encoded.
