# MIA-M10Q — GNSS receiver

[Hardware reference](README.md) · [Task ownership](../TASKS.md) · [Source component](../../hardware/MIA_M10Q/) · [Public header](../../hardware/MIA_M10Q/include/MIA_M10Q.h)

Manages an on-demand GNSS UART worker with independent named consumers for UTC and position.

**Namespace:** `hardware::gps` · **Include:** `#include "MIA_M10Q.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | On-demand GPS task; callers use task-context request/release and snapshots |
| UART1 | 38400 8N1; TX GPIO43/RX GPIO44; PPS13 unused |
| Power | BLDO1 main rail; retain backup domain; active UART no-light-sleep guard |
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
| `esp_err_t request(const char *consumer)` | After Startup; unique name copied. First owner creates worker. ESP_OK accepted, not fix/configuration success. |
| `esp_err_t release(const char *consumer)` | Last release waits bounded for shutdown; retain final ownership on cleanup error/timeout to retry. Never ISR/EventBus callback. |
| `bool has_request(const char *consumer)` | Task-context ownership query. |
| `Snapshot get_snapshot()` | Task-safe value copy; checks age/current flags; no UART/I2C. |

## Public types and constants

`max_consumers=8`, `max_consumer_name=31`, `freshness_us=3000000`. `State : uint8_t`: off, starting, acquiring, running, stopping, fault. `FixType : uint8_t`: none=0, dead_reckoning=1, fix_2d=2, fix_3d=3, combined=4, time_only=5, unknown=255.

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
| `received_at_us` | Monotonic receipt time, not exact GNSS epoch. |

### Snapshot

| Field(s) | Meaning |
| --- | --- |
| `state, last_error, cleanup_error` | Lifecycle and actual errors. |
| `active_consumers, generation` | Owner count and receiver generation. |
| `powered, power_known, uart_active, sleep_guard_active, configured` | Rail result/validity, UART, PM guard, CFG-VALSET ACK. |
| `latest_fix, satellites_used, navigation_epoch_ms, last_pvt_us` | Latest fix metadata and times. |
| `pvt_frames, checksum_errors, oversize_frames, uart_errors, configuration_attempts` | uint32_t diagnostic counters. |
| `position, utc` | Independent cached Position and Utc. |

## Operation, errors and power behavior

First owner powers/configures receiver; last release shuts down worker/rail/guard. Invalid consumer name returns ESP_ERR_INVALID_ARG; duplicate request, unmatched release, not-ready startup or fault/stopping admission returns ESP_ERR_INVALID_STATE where applicable; unavailable slot/allocation returns ESP_ERR_NO_MEM. A successful request still requires matching release even after async failure. UBX CFG-VALSET RAM configuration requires ACK (up to 3 attempts, 2 s deadline); bounded 256-byte payload and checksum, NAV-PVT 92 bytes. UTC and position independently validated; 3 s freshness/watchdog. Never invent location or time, and do not treat stale released-session snapshots as current. Fault still requires release; ownership retained on final cleanup failure. GPSService provides higher-level cache, periodic/continuous scheduling and application position requests; TimeService can independently request the receiver. Stage 7 pauses both consumers, not arbitrary rails behind owners.

## Usage

```cpp
// Application should normally use GPSService:
auto status = services::gps_service::get_status();
// Check status.position.state and altitude_valid before presenting data.
```


Historical design and validation: [MIA_M10Q.md](../MIA_M10Q.md).

## Satellite observations

RAM-only configuration enables UBX-NAV-SAT on UART1 once per navigation epoch (1 Hz). The parser accepts the full version-1 variable-length message (8 + 12 × numSvs bytes), including all 255 possible records, and retains the first 64 entries. Counts include every entry, even when the stored list is truncated. `Snapshot::satellites` contains GNSS/SV identifiers, C/N0 (dB-Hz), raw quality indicator and navigation-used flag. `visible` is the receiver-reported list size, not guaranteed geometric visibility; `received` counts quality >= 2 with nonzero C/N0 (including detected but unusable); `tracked` counts quality >= 4; `used` counts the NAV-SAT used bit. Data expires after 3 seconds, on stop/fault or a new session. NAV-SAT does not reset the existing NAV-PVT watchdog or establish a position/UTC fix. No new task or hardware polling. Reference: u-blox M10 SPG 5.10 interface description UBX-21035062, NAV-SAT and CFG-MSGOUT.
