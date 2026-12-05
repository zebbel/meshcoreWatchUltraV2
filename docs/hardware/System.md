# System — CPU and sleep policy

[Hardware reference](README.md) · [Task ownership](../TASKS.md) · [Source component](../../hardware/System/) · [Public header](../../hardware/System/include/System.h)

Configures ESP32-S3 dynamic frequency scaling and automatic light sleep; protects native USB operation when external power is present.

**Namespace:** `hardware::system` · **Include:** `#include "System.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Main |
| CPU | 80–240 MHz DFS; APB 80 MHz |
| USB | SDK USB Serial/JTAG protection plus VBUS no-light-sleep lock |
| Task | None |

## Dependencies and control flow

```mermaid
flowchart TD
A["Main hardware init"] --> B["System init"]
B --> C["Enable DFS and automatic light sleep"]
P["Cached PMU sample"] --> U["update_usb_power"]
U --> D{"Valid battery-only?"}
D -->|Yes| R["Release VBUS lock"]
D -->|No| L["Hold VBUS lock"]
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main once; configure power management and hold USB lock pending valid power sample. |
| `void update_usb_power(bool valid, bool connected)` | Main only; idempotently update sleep guard from cached PMU state. No I2C. |

## Public types and constants

No public custom structures or constants. Parameters are booleans: `valid` indicates a successful PMU status read; `connected` is supplied from `BatteryState::external_power_possible` (VBUS good OR VINDPM), not the normal charger indication used by WatchUI.

## Operation, errors and power behavior

Requires SDK PM, tickless idle and USB Serial/JTAG connection protection. An invalid sample retains/acquires protection, not evidence that USB is unplugged. The lock is independent of other SDK/driver locks; releasing it does not guarantee sleep. Display sleep does not imply system light sleep. An ambiguous PMU input can keep this guard held without keeping the display awake. Active GPS and SD work may prevent light sleep. No deep-sleep substitution or power-off API here; use [PowerService](../services/PowerService.md).

The global maximum changed from 160 to 240 MHz during Stage 8.10; the minimum remains 80 MHz. [LvglPort](../watch_ui/LvglPort.md) uses a scoped maximum-frequency lock for render and DMA drain. The ceiling applies to all tasks, not just UI. Stage 8.16 does not change frequency, sleep policy or lock ownership. Stage 9.1 adds [PowerDiagnostics](PowerDiagnostics.md) without changing this policy. SDK-reported wake causes and light-sleep call durations are recorded during valid non-charging diagnostic windows; guard-held and confirmed battery-only time are reported separately without changing the existing safety policy. These are diagnostic proxies, not exact hardware residency or verified savings.

## Usage

Foundation calls this automatically. Use PowerService diagnostics and the [battery-session measurement procedure](PowerDiagnostics.md) rather than changing PM locks from WatchApplication.
