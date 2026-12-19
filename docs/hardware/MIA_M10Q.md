# MIA-M10Q — GNSS receiver

[Hardware reference](README.md) · [Task ownership](../TASKS.md) · [Source component](../../hardware/MIA_M10Q/) · [Public header](../../hardware/MIA_M10Q/include/MIA_M10Q.h)

Manages an on-demand GNSS UART worker with independent named consumers for UTC and position.

**Namespace:** `hardware::gps` · **Include:** `#include "MIA_M10Q.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | On-demand GPS task; callers use task-context request/release and snapshots |
| UART1 | 38400 8N1; TX GPIO43/RX GPIO44; PPS13 unused |
| Power | BLDO1 main rail; retain backup domain; UART transaction / synchronized-stream-window no-light-sleep guard; held continuously while stream timing is unknown |
| Worker | Priority 4, 5120 B, pinned CPU1 |
| Consumers | TimeService and GPSService independently |

## Dependencies and control flow

```mermaid
flowchart TD
T["TimeService"] --> R["Named request / release"]
G["GPSService"] --> R
R --> W["GPS worker"]
W --> U["UART1 UBX"]
W --> P["AXP2101 BLDO1 / PM guard"]
W --> S["Position and UTC snapshot"]
S --> T
S --> G
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t request(const char *consumer, bool streaming=true)` | After Startup; unique name copied. First owner creates worker. `false` requests power without navigation output. ESP_OK accepted, not fix/configuration success. |
| `esp_err_t set_streaming(const char *consumer, bool streaming)` | Change an existing owner’s output demand; any streaming owner enables 1 Hz output. ACK is asynchronous. |
| `esp_err_t release(const char *consumer)` | Last release waits bounded for shutdown; retain final ownership on cleanup error/timeout to retry. Never ISR/EventBus callback. |
| `bool has_request(const char *consumer, bool streaming=true)` | Task-context ownership query. |
| `Snapshot get_snapshot()` | Task-safe value copy; checks age/current flags; no UART/I2C. |

## Public types and constants

`max_consumers=8`, `max_consumer_name=31`, `freshness_us=3000000`. `State : uint8_t`: off, starting, acquiring, running, stopping, fault, standby. `FixType : uint8_t`: none=0, dead_reckoning=1, fix_2d=2, fix_3d=3, combined=4, time_only=5, unknown=255.

### Position

| Field(s) | Meaning |
| --- | --- |
| `available, current, altitude_valid` | Observation existence, current-session/freshness flag, valid altitude. |
| `fix, satellites` | FixType and uint8_t used satellites. |
| `latitude_e7, longitude_e7` | int32_t degrees × 10^7. |
| `altitude_msl_mm, ground_speed_mm_s, heading_e5` | int32_t altitude MSL mm, speed mm/s, course degrees × 10^5 (not compass). |
| `horizontal_accuracy_mm, vertical_accuracy_mm, speed_accuracy_mm_s, heading_accuracy_e5` | uint32_t estimates in matching units. |
| `received_at_us` | int64_t monotonic frame completion. |

### Utc

| Field(s) | Meaning |
| --- | --- |
| `available, current` | Valid observation exists/current. |
| `confirmation_available, confirmed_date, confirmed_time` | Receiver confirmation flags. |
| `unix_seconds, nanoseconds, accuracy_ns` | uint32_t UTC seconds, normalized positive fractional ns, estimated accuracy ns. |
| `received_at_us` | Monotonic receipt time of a naturally emitted NAV-PVT, not exact GNSS epoch. |

### Snapshot

| Field(s) | Meaning |
| --- | --- |
| `state, last_error, cleanup_error` | Lifecycle and actual errors. |
| `active_consumers, generation` | Owner count and receiver generation. |
| `powered, power_known, uart_active, sleep_guard_active, configured` | Rail result/validity, UART, current transaction guard, CFG-VALSET ACK. The guard can be inactive while the receiver is powered. |
| `streaming` | Automatic NAV-PVT/NAV-SAT output enabled and acknowledged; false also during configuration. |
| `wake_lead_ms` | Effective boot-local UART wake lead in milliseconds, retained across receiver sessions and shutdown; 50 ms after reboot. |
| `latest_fix, satellites_used, navigation_epoch_ms, last_pvt_us` | Latest fix metadata and times. |
| `pvt_frames, checksum_errors, oversize_frames, uart_errors, configuration_attempts` | uint32_t diagnostic counters. |
| `position, utc` | Independent cached Position and Utc. |

## Operation, errors and power behavior

First owner powers/configures receiver; last release shuts down worker/rail/guard. Invalid consumer name returns ESP_ERR_INVALID_ARG; duplicate request, unmatched release, not-ready startup or fault/stopping admission returns ESP_ERR_INVALID_STATE where applicable; unavailable slot/allocation returns ESP_ERR_NO_MEM. A successful request still requires matching release even after async failure. UBX CFG-VALSET RAM configuration requires ACK (up to 3 attempts, 2 s deadline); bounded UBX parser and checksum, NAV-PVT 92 bytes, NAV-SAT up to 3068 bytes of payload. UTC and position independently validated; 3 s freshness; watchdog only while streaming. Never invent location or time, and do not treat stale released-session snapshots as current. Fault still requires release; ownership retained on final cleanup failure. GPSService provides higher-level cache, periodic/continuous scheduling and application position requests; TimeService can independently request the receiver. Stage 7 pauses both consumers, not arbitrary rails behind owners.

## Usage

```cpp
// Application should normally use GPSService:
auto status = services::gps_service::get_status();
// Check status.position.state and altitude_valid before presenting data.
```


Historical design and validation: [MIA_M10Q.md](../MIA_M10Q.md).

## Satellite observations

RAM-only configuration enables automatic 1 Hz NAV-PVT/NAV-SAT UBX output and disables NMEA output on UART1. The parser accepts the full version-1 variable-length message (8 + 12 × numSvs bytes), including all 255 possible records, and retains the first 64 entries. Counts include every entry, even when the stored list is truncated. `Snapshot::satellites` contains GNSS/SV identifiers, C/N0 (dB-Hz), raw quality indicator and navigation-used flag. `visible` is the receiver-reported list size, not guaranteed geometric visibility; `received` counts quality >= 2 with nonzero C/N0 (including detected but unusable); `tracked` counts quality >= 4; `used` counts the NAV-SAT used bit. Data expires after 3 seconds, on stop/fault or a new session. NAV-SAT does not reset the existing NAV-PVT watchdog or establish a position/UTC fix. No additional task or application-side polling. Reference: u-blox M10 SPG 5.10 interface description UBX-21035062, NAV-SAT and CFG-MSGOUT.


## Synchronized UART streaming

When streaming is requested, the receiver configures automatic 1 Hz NAV-PVT and NAV-SAT output
directly using acknowledged RAM-only CFG-VALSET (up to three attempts).
The receiver stays powered and continues its normal acquisition/navigation.
The existing worker holds `ESP_PM_NO_LIGHT_SLEEP` during startup, reception
windows, timing recovery and cleanup. No UART RX wakeup, PPS dependency,
additional worker, or PMU power-cycle is introduced. The backup supply is unchanged.

Initially the guard stays held. The driver learns the arrival phase from two
complete PVT/SAT pairs with matching navigation epochs and a measured interval
of 750–1250 ms. It estimates the burst beginning from the receipt times and UART
wire lengths, then schedules a queue timeout before the next expected burst
using a boot-local adaptive wake lead (initially 50 ms). If at least 100 ms of idle time remains, it releases the guard. On wake it
reacquires the guard before reading the next burst. Early UART activity,
incomplete bursts or shifted timing cause guarded resynchronization, extending
the lead by 10 ms per synchronization loss up to 600 ms. The learned value
is retained in RAM across receiver sessions, including periodic GPS power-off,
and resets only on firmware reboot. Initial phase learning, absence of a
position fix, and normal stop do not increase the lead. A partial frame or long burst does not permit
sleep. If timing cannot be established, the guard stays held; position, UTC, and
satellite parsing continue as in the original streaming driver. The 3 s PVT
watchdog still faults and cleans up if the stream itself stops.

The GPS guard only permits automatic light sleep; USB, display, radio and other
subsystem locks may prevent it. The original sleep diagnostics account for GPS
guard time independently of the actual sleep time.

**Clock synchronization:** naturally emitted PVT provides timed UTC observations
directly. TimeService's accuracy, validity, freshness and ownership rules remain
unchanged. The UTC observation expires after 3 seconds. Unexpected early UART
activity is discarded before relearning the phase.

Expected healthy startup logs:
`Using 1 Hz streaming; learning UART burst timing` and then
`Stream synchronized; light sleep allowed between bursts (lead=50 ms)`.
A timing-lost log shows the previous and new lead; the guard is held while
relearning, not a GPS fix fault. The new value is published to GPSService even
if the next burst is missing. The driver does not persist it to NVS.

On-device validation: check no-fix satellite data and outdoor fix, GPS on/off and
timeout, GPS clock sync, simultaneous TimeService/position ownership and
display-off sleep diagnostics under the same radio/BLE conditions. Sleep
diagnostics do not measure electrical current.

## Powered with UART output quiet

When all current owners request power only, the worker configures NAV-PVT and NAV-SAT message rates to zero (RAM CFG-VALSET with ACK). The navigation engine remains powered and its measurement/navigation rate stays 1 Hz. The worker releases the no-light-sleep guard, waits indefinitely for a command, and does not run the PVT watchdog. `State::standby` means UART output standby, not GNSS engine sleep. A new demand switches message rates to one and relearns the stream phase without resetting the receiver or cycling its rail. A TimeService streaming request is independent of GPSService. Only the last owner releases the rail. Actual module current and real sleep residency must be measured on hardware.
