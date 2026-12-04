# BHI260AP — motion and step sensing

[Hardware reference](README.md) · [Task ownership](../TASKS.md) · [Source component](../../hardware/BHI260AP/) · [Public header](../../hardware/BHI260AP/include/BHI260AP.h)

Runs Bosch Klio firmware in the sensor hub RAM and exposes independent virtual motion sensors, cached steps and optional one-shot vector samples.

**Namespace:** `hardware::bhi260ap` · **Include:** `#include "BHI260AP.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Main init/loop; task-safe requests/snapshots |
| I2C0 | 0x28, 400 kHz |
| IRQ | GPIO8 active high; wake and non-wake FIFO/fault interrupts enabled |
| Power | ALDO4 1.8 V; off with no requested supported feature |
| Firmware | Pinned unmodified BHI2xy SensorAPI; 123,696-byte Klio RAM binary |
| Memory | PSRAM Bosch context and 2048-byte FIFO; internal I2C staging |
| Task | None; staged firmware load in Main |

## Dependencies and control flow

```mermaid
flowchart TD
M["Main driver loop"] --> B["Bosch SensorAPI"]
B --> H["BHI260AP virtual sensors"]
H -->|GPIO8| M
M --> S["Cached motion status"]
S --> W["WatchUI bridge / application"]
W -->|Feature mailbox| M
M --> E["EventBus hints"]
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `constexpr FeatureMask bit(Feature f)` | Convert valid feature enum (0..7) to mask bit; invalid yields zero. |
| `esp_err_t init()` | Main only; queue default features; firmware/discovery advance on later passes. |
| `void loop()` | Main only; progress boot, requests, FIFO/IRQ and retries. |
| `bool request_enabled(Feature feature, bool enabled)` | Task-safe latest-wins acceptance. For accel/gyro true requests one sample, false cancels; repeated true while pending idempotent. |
| `bool request_refresh()` | Task-safe explicit FIFO refresh; compare refresh_completed/error; may yield no new on-change data. |
| `bool request_retry()` | Task-safe explicit retry of optional hardware fault; preserve requested features. |
| `Status get_status()` | Task-safe cached copy; no hardware I/O. |

## Public types and constants

`FeatureMask = uint16_t`; `default_features = bit(Feature::wrist) | bit(Feature::step_counter)`. `Feature : uint8_t` values in declaration order: wrist, step_counter, activity, stationary, significant_motion, orientation, accelerometer, gyroscope. Capabilities are discovered from actual firmware, not assumed.

| Feature | Virtual ID | Default | Meaning |
| --- | ---: | --- | --- |
| wrist | 67 | On | Wrist detection hint |
| step_counter | 52 | On | Cached cumulative count, non-wake FIFO |
| activity | 63 | Off | Activity bit masks |
| stationary | 75 | Off | Detection sequence |
| significant_motion | 55 | Off | Detection sequence; rearm after detection |
| orientation | 69 | Off | Four-way orientation, non-wake FIFO |
| accelerometer | 4 | Off | One corrected sample, auto-disable |
| gyroscope | 13 | Off | One corrected sample, auto-disable |

`State : uint8_t`: uninitialized, off, starting, ready, fault. `Orientation : uint8_t`: portrait, landscape_left, portrait_inverted, landscape_right. `SampleState : uint8_t`: idle, pending, received, timeout, cancelled, unsupported, failed. `Activity : uint8_t` bit flags: still (bit 0), walking (1), running (2), bicycle (3), vehicle (4), tilting (5), vehicle_still (6).

### VectorSample

| Field(s) | Meaning |
| --- | --- |
| `state` | SampleState for one-shot acquisition. |
| `x, y, z` | int16_t corrected Bosch counts, not SI units. |
| `range` | uint16_t full-scale g or degrees/s. |
| `sequence, observed_at_us` | uint32_t sample sequence and int64_t host receipt time. |

### Status

| Field(s) | Meaning |
| --- | --- |
| `state, requested, active, supported` | Lifecycle and feature masks; requested is not applied. |
| `capabilities_known, rail_known, rail_on` | Validity of discovery and power state. |
| `product_id, chip_id, kernel_version` | Sensor/firmware identity. |
| `generation, revision, dropped_events` | Boot/session generation, snapshot revision and rejected hints. |
| `last_error, transport_error, bosch_error` | ESP, transport and signed Bosch API error. |
| `wrist_sequence, stationary_sequence, significant_sequence` | Observed detection counters. |
| `wrist_at_us, stationary_at_us, significant_at_us` | Host detection receipt times. |
| `steps_valid, steps, step_epoch, steps_observed_at_us` | Raw cumulative count, discontinuity epoch and receipt time; not daily/persisted steps. |
| `activity_active, activity_known, activity_last_flags, activity_observed_at_us` | Activity bitsets, raw flags and observation time. |
| `orientation_valid, orientation, orientation_observed_at_us` | Four-way orientation and validity/time. |
| `accelerometer, gyroscope` | Independent VectorSample values. |
| `fifo_overflows, malformed_reports` | Diagnostic counters. |
| `refresh_completed, refreshed_at_us, refresh_error` | Asynchronous explicit-refresh outcome. |

## Operation, errors and power behavior

Firmware upload uses at most eight 64-byte chunks per Main pass. Do not program sensor flash. Both FIFO interrupt channels are enabled; step/orientation records may now trigger CPU wake, even when wrist is disabled. The additional wake frequency and battery cost have not been measured. Explicit refresh remains available; no idle FIFO polling. FIFO overflow invalidates affected data. Feature masks distinguish supported/requested/applied; no fallback wrist algorithm. One-shot accel/gyro operates at 25 Hz with 1 s acquisition timeout and 50 ms service deadlines while pending; samples auto-disable. Disabling all supported requested features powers off sensor; later enable reloads firmware. Fault masks only sensor IRQ/wake, attempts power-off and frees allocations; retry explicit. Stage 7 suspends features for shutdown, restores persistent feature intent on failure; one-shots are not restarted. Battery wrist wake confirmed in 8.5; other physical motion accuracy and current measurement remain deferred. `WristTilt` and `MotionStatusChanged` hints are not per-sample delivery guarantees. See [Bosch integration history](../BHI260AP.md) for precise pin/hash and license.

## Usage

```cpp
auto motion = hardware::bhi260ap::get_status();
if (motion.steps_valid) {
    // Display motion.steps and track motion.step_epoch.
}
// To refresh, submit once on an explicit action, not each tick:
bool accepted = hardware::bhi260ap::request_refresh();
// Later inspect refresh_completed, refresh_error and steps_valid.
```


Historical design and validation: [BHI260AP.md](../BHI260AP.md).

### Stage 8.5 wrist investigation

The known wrist-wake issue predates Stage 8. Source inspection confirms sensor 67 requested and cached detection sequence path; pinned Bosch header defines separate wake gesture ID 57, not proven equivalent. No sensor algorithm, firmware, rate or IRQ mask changes in the original 8.5 delivery. Optional cached diagnostic logging is available through `input::set_wrist_diagnostics(true)` and `input::log_wrist_status()`; explicit refresh remains the existing mailbox. See [Input](../watch_ui/Input.md). Startup enablement is not proof of detection or CPU wake.

### Stage 8.5 wrist initialization correction (historical; superseded below)

User observed reversed wrist detection with the original 180° Z remap. Identity mapping corrected the raise/lower direction, but wrist wake failed when temporary application diagnostics/refresh were removed. One explicit automatic FIFO refresh restored observed detections and user-reported battery wake. Exact initialization fault is not established.

The approved correction applies identity mapping to both physical accelerometer and gyroscope, and primes the FIFO after each successful wrist enable in Main, using the existing drain and GPIO rearm path. The first drain runs even with GPIO8 low; pending flags may require bounded follow-up (existing 2 s refresh budget). A timeout warns and leaves ordinary IRQ service in place; transport/stuck-line/rearm faults use existing cleanup. Disable/power-down cancels startup service. Explicit refresh completion token is unaffected. No ongoing polling, no new task, no sensor substitution. Step-only mode does not prime. `Initial wrist FIFO service complete; wrist=...` indicates a successful drain, not a verified gesture or IRQ. Fresh-boot battery wake and other IMU axis accuracy still need target checks.

### Stage 8.5 FIFO interrupt correction and cleanup (current)

The initial post-enable FIFO service did not restore reliable wrist wake on target. Comparison with original `zebbel/meshcoreWatchUltra` commit `b84ace40bbb1e9bcd225bf678ce10c97ba67bff1` showed both FIFO IRQ channels enabled in V1. V2 retained the Klio firmware and GPIO8 high-level wake; removing `BHY2_ICTL_DISABLE_FIFO_NW` from the V2 mask restored wrist wake according to the user's test, with the earlier startup workaround still installed. This isolates the mask change in that configuration; exact FIFO routing is not established.

The approved cleanup retains identity orientation and both FIFO interrupts, masks status/debug as before, and removes all startup-prime state, deadlines and forced post-enable drains. Existing normal IRQ/level-driven drain, boot FIFO processing, explicit refresh, raw acquisition, feature independence, fault handling and rearm are unchanged. The startup log now reports `GPIO8 high-level wake, both FIFO IRQs enabled`. User-provided native log confirms both IRQs enabled and sensors 67/52 active. User confirmed wrist wake on battery without BOOT/manual refresh or startup prime; published in `d7adbf3`. Step counting/other IMU axes and current impact remain unmeasured; CPU wake frequency and power measurement are planned in Stage 9. Stage 8.6 makes no driver changes.
