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
U --> D{"Valid sample and sleep guard not required?"}
D -->|Yes| R["Release VBUS lock"]
D -->|No| L["Hold VBUS lock"]
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main once; configure power management, hold USB lock pending valid PMU sample and register native host-edge idle monitor. |
| `bool consume_usb_host_change(bool &connected)` | Main only; return a coalesced host change and always supply current cached native USB host status. |
| `void update_usb_power(bool valid, bool connected)` | Main only; idempotently update sleep guard from cached PMU state. No I2C. |

## Public types and constants

No public custom structures or constants. Parameters are booleans: `valid` indicates a successful PMU status read; `connected` is supplied from `BatteryState::sleep_guard_required` in Stage 9.2, not the normal charger indication or the stricter shutdown flag. The boolean argument is a guard requirement, not proof of a physical connection.

## Operation, errors and power behavior

Requires SDK PM, tickless idle and USB Serial/JTAG connection protection. An invalid sample retains/acquires protection, not evidence that USB is unplugged. The lock is independent of other SDK/driver locks; releasing it does not guarantee sleep. Display sleep does not imply system light sleep. An ambiguous PMU input can keep this guard held without keeping the display awake. Active GPS and SD work may prevent light sleep. No deep-sleep substitution or power-off API here; use [PowerService](../services/PowerService.md).

The global maximum changed from 160 to 240 MHz during Stage 8.10; the minimum remains 80 MHz. [LvglPort](../watch_ui/LvglPort.md) uses a scoped maximum-frequency lock for render and DMA drain. The ceiling applies to all tasks. The production SDK configuration uses `CONFIG_FREERTOS_HZ=100` and `CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP=2` (20 ms expected idle threshold). This is not a guaranteed sleep duration. Tickless idle and native USB protection remain enabled.

### Native USB monitoring and PMU guard

System's CPU0 idle hook reads the SDK's cached USB Serial/JTAG connection state and signals Main only on a change; Main also compares the state directly to recover if hook registration fails. No new task, I2C access or timer in the hook. Initial host state seeds the PMU driver. Native host presence is an independent veto; host absence alone cannot prove battery-only operation. Main forwards PMU `sleep_guard_required`, not the display charger indication or shutdown authorization. The existing lock is held for unknown power or guard-required samples. See [AXP2101](AXP2101.md) for retained IRQ/ADC corroboration, cold-start and settle policies. Keep the two independent USB protections. Use [PowerService](../services/PowerService.md) for graceful cutoff; System does not authorize shutdown.

### Production SDK power-management fast path

Repository-owned hidden `MESHCORE_PM_FAST_PATH` in `hardware/System/Kconfig` defaults to y on the ESP32-S3 with PM and tickless idle enabled; it selects `PM_SLP_IRAM_OPT` and `PM_RTOS_IDLE_OPT` (the first also selects `ESP_TIMER_IN_IRAM`). The saved configuration must enable all three; `System.cpp` rejects an unintended change to the accepted threshold or IRAM settings. SDK linker moves sleep/idle functions to IRAM. Stage 9.4 native build and functional tests passed with 8480 bytes less free internal heap after BLE initialization; stationary known sleep-call time was 83.18% versus 81.46% previously, with comparable 90 ms BLE intervals. No claim of exact CPU residency or electrical savings. The RTC calibration interval, peripheral wake sources, retention settings and CPU frequency are unchanged.

### Stage 9.6 production cleanup

`PM_PROFILING`, `ESP_TIMER_PROFILING` and `PM_LIGHT_SLEEP_CALLBACKS` are disabled. The former battery-session measurement component, counters and connected-BOOT replay are retired, but ordinary System/PMU transition and fault logs remain. No periodic instrumentation or new wake source. The startup line `Production PM: 100 Hz, 20 ms idle threshold, SDK IRAM fast path enabled, profiling disabled` confirms the checked build configuration. The pre-existing PowerService status/heap snapshots and explicit lock dump API remain; the SDK no longer records lock durations. See [migration](../DEVELOPMENT.md#stage-96-migration-from-stage-94) and [archived measurements](PowerDiagnostics.md). Stage 9.6 native validation is pending.
