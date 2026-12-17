# TimeService — UTC policy

[Services](README.md) · [Header](../../services/TimeService/include/TimeService.h) · [RTC](../hardware/PCF85063A.md) · [GNSS](../hardware/MIA_M10Q.md)

Namespace `services::time_service`. Main owns synchronization. Restore valid RTC at startup; check every 900 seconds, correct system difference greater than 2 seconds. GNSS due after 23 hours of valid time or immediately when invalid; initial acquisition timeout 60 s, doubles on failure up to 300 s with valid UTC / 900 s invalid; hourly retry. UTC validity and position fix independent. GNSS time requires resolved valid calendar, confirmation when available, accuracy ≤100 ms. Opportunistic sync once per active receiver generation. Failed RTC write retains repair pending. Phone UTC bridge uses the same policy. No timezone in hardware or UTC service.

```mermaid
flowchart TD
R["PCF85063A RTC"] --> T["TimeService Main"]
G["GNSS UTC snapshot"] --> T
P["Authenticated phone time bridge"] --> T
T --> C["ESP system UTC clock"]
T -->|Repair or synchronize| R
T -->|Independent named request| G
```

## Stage 10.4 GPS CLI and validity

The authenticated local companion `gps sync` command queues the existing `request_sync()` mailbox. `gps once -s` queues that request alongside the independent GPSService position request. Success is admission, not proof of synchronization. The existing authenticated phone UTC command/ticket bridge is unchanged. No new task, polling, stored time preference or hardware owner is introduced.

TimeService now explicitly rejects cached UTC samples from a receiver that is not running and configured, and rejects age at or beyond the existing 3 s freshness threshold. Resolved valid calendar, confirmation when available, normalized fraction, monotonic receipt, non-reused samples, RTC range and ≤100 ms accuracy remain required. Time-only GNSS fixes remain eligible; a valid position is not required for UTC. RTC recovery, authenticated phone correction and GNSS retry behavior stay unchanged.

The upstream optional GPS anti-spoofing guard also includes a build-time epoch window, trusted-position requirement, correction-step/drift budget, and a manual alert-acceptance policy. These are not activated here: a stationary reference/trusted-position requirement and a hard correction limit could prevent legitimate recovery or time-only operation on a mobile watch. A separate agreed mobile time-security policy is needed before adding them. The current native checks enforce source quality and freshness, not cryptographic GNSS authenticity. See the [GPSService CLI](GPSService.md) and [Stage 10 handover](https://github.com/zebbel/meshcoreWatchUltraV2/blob/78129ddf770861697f8d8234c309270e7ace37af/MESHCORE_V1_19_UPDATE_HANDOVER.md).

## API

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main startup; RTC probe/read and initialize deadlines. |
| `void loop()` | Main only; execute due checks, mailbox and acquisition policy. |
| `void set_power_suspended(bool suspended)` | Main only; reversible shutdown interlock, preserve pending synchronization and RTC policy; release own GPS request. |
| `Status get_status()` | Task-safe cached copy. |
| `bool is_valid()` | Task-safe UTC validity. |
| `esp_err_t read_utc(uint32_t &seconds)` | Task-safe native system UTC read; error if invalid/out of range. |
| `uint32_t now_utc()` | UTC seconds or zero when invalid. |
| `esp_err_t request_sync()` | Task-safe accepted mailbox request, not synchronized yet. |
| `esp_err_t synchronize_from_phone(uint32_t unix_seconds)` | Task-safe latest-wins mailbox; caller authenticates and authorizes phone. |

`Source : uint8_t`: none, rtc, gps, smartphone.

### Status

| Field(s) | Meaning |
| --- | --- |
| `valid, rtc_available, rtc_valid, gps_sync_active` | UTC validity, RTC availability/validity and named GPS ownership/sync activity. |
| `rtc_write_pending` | RTC repair needed. |
| `source` | Last accepted UTC source. |
| `last_sync_utc, last_external_sync_utc` | UTC seconds. |
| `last_correction_us` | Signed clock adjustment. |
| `next_rtc_check_us, next_sync_us, acquisition_deadline_us` | Monotonic deadlines. |
| `acquisition_timeout_s, consecutive_failures, external_updates, attempts` | Acquisition policy and counters. |
| `last_error, rtc_error, gps_error` | Separate result codes. |

## Application usage

```cpp
uint32_t utc = 0;
if (services::time_service::read_utc(utc) == ESP_OK) {
    // Convert UTC to the user's desired display timezone.
} else {
    // Show unknown time, not a fabricated clock.
}
```

Release only TimeService's named request; retry cleanup after 5 s if needed. GPSService may use fresh position from an independent TimeService acquisition. Shutdown suspends acquisition reversibly. Historical [TimeService record](../TimeService.md).


## Low-power GNSS sampling

The GPS UART worker normally polls NAV-PVT and NAV-SAT. A polled UTC value can be
older than its host receipt time, so it is not used as a clock correction.
When TimeService is eligible to sync (including opportunistic synchronization)
and cannot accept the current UTC snapshot, it sends a coalesced
`gps::request_utc_sample()` hint to an active receiver. This is separate from
named ownership and does not start GPS. The worker opens a short, acknowledged
periodic NAV-PVT output window only after a poll indicates usable UTC, then returns
to poll-only output. TimeService consumes the fresh naturally emitted observation
under its original quality, age, timeout, RTC and independent ownership rules.

If the driver switches to synchronized streaming, naturally emitted PVT messages
provide the timed UTC observations directly. The sleep guard covers their expected
UART receive windows; unexpected early buffered data is discarded before relearning
the stream phase so it cannot be used as a delayed UTC observation.
