# Buttons — BOOT and POWER

[Hardware reference](README.md) · [Task ownership](../TASKS.md) · [Source component](../../hardware/Buttons/) · [Public header](../../hardware/Buttons/include/Buttons.h)

Provides one cached interface to the BOOT GPIO and the PMU-classified POWER key; it does not choose UI actions.

**Namespace:** `hardware::buttons` · **Include:** `#include "Buttons.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Main init/loop; cached task-safe status |
| BOOT | GPIO0 active-low pull-up, boot strap, 30 ms debounce |
| POWER | AXP2101 PWRON via GPIO7; 2 s long IRQ, 10 s hardware cutoff |
| Task | None |

## Dependencies and control flow

```mermaid
flowchart TD
B["BOOT GPIO0"] --> M["Main debounce"]
P["AXP2101 POWER flags"] --> S["Cached key state"]
M --> S
S --> U["WatchUI bridge"]
S --> Q["PowerService confirmation sequence"]
M --> E["EventBus hints"]
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t init()` | Main only; setup BOOT IRQ/wake; failure leaves POWER functional. |
| `void loop()` | Main only; sample pending edges and debounce deadline, rearm opposite level. |
| `Status get_status()` | Task-safe copy of independently consistent BOOT/POWER snapshots; no GPIO or I2C. |

## Public types and constants

### KeyState

| Field(s) | Meaning |
| --- | --- |
| `level_known, pressed` | Validity and cached inferred level. |
| `press_sequence, release_sequence` | uint32_t observed edge counters. |
| `short_sequence, long_sequence` | uint32_t POWER classification counters; BOOT does not classify long/short. |
| `dropped_events` | uint32_t rejected edge/long hints. |
| `observed_at_us` | int64_t monotonic observation time. |

### Status

| Field(s) | Meaning |
| --- | --- |
| `boot, power` | KeyState snapshots, not simultaneous physical measurement. |
| `boot_error` | esp_err_t BOOT hardware error. |

## Operation, errors and power behavior

BOOT rearms opposite raw level for both interrupt and automatic light-sleep wake; no idle poll, no synthetic initial press. Short pulses can be missed. Never drive GPIO0 as output. POWER uses PMU flags; coalescence is not exact chronological ordering. `ButtonPressed`, `ButtonReleased`, `ButtonLongPressed` and legacy `PowerKeyShortPressed` events are hints. Long POWER wakes UI and increments the PowerService confirmation sequence; it never confirms graceful shutdown. The PMU independent 10 s cutoff may act even when ESP32 is frozen. See [AXP2101](AXP2101.md) and [PowerService](../services/PowerService.md).

## Usage

```cpp
auto keys = hardware::buttons::get_status();
if (keys.boot.level_known && keys.boot.pressed) {
    // Cached BOOT level; do not assume every edge was observed.
}
```


Historical design and validation: [Buttons.md](../Buttons.md).

### Stage 8.5 derived classification

The hardware driver is unchanged. Main WatchUI bridge derives short/long BOOT events from known debounced sequence snapshots and one-shot Scheduler deadline; `KeyState.short_sequence/long_sequence` remain POWER-only. Derived core BOOT long is separate from PMU `ButtonLongPressed{power}` and cannot request shutdown. See [Input](../watch_ui/Input.md). Logical UI source gates do not change GPIO wake or POWER cutoff.
