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

The global maximum changed from 160 to 240 MHz during Stage 8.10; the minimum remains 80 MHz. [LvglPort](../watch_ui/LvglPort.md) uses a scoped maximum-frequency lock for render and DMA drain. The ceiling applies to all tasks, not just UI. Stage 8.16 does not change frequency, sleep policy or lock ownership. Stage 9.1 adds [PowerDiagnostics](PowerDiagnostics.md) without changing this policy. SDK-reported wake causes and light-sleep call durations are recorded during valid non-charging diagnostic windows; guard-held and confirmed battery-only time are reported separately without changing the existing safety policy. These are diagnostic proxies, not exact hardware residency or verified savings.

## Usage

Foundation calls this automatically. Use PowerService diagnostics and the [battery-session measurement procedure](PowerDiagnostics.md) rather than changing PM locks from WatchApplication.

### Stage 9.2

The application guard releases for corroborated low-input battery discharge, or (revised 9.2) a successfully read near-full-scale unavailable VBUS ADC code with both VBUS good and VINDPM clear and valid battery-discharge status (see [AXP2101](AXP2101.md)). Other invalid/ambiguous readings or unresolved PMU IRQ service retain the guard. The original `external_power_possible` and final shutdown interlock are unchanged. The SDK USB Serial/JTAG sleep protection remains enabled. No CPU frequency, PM lock implementation, BLE configuration, charging current or voltage changes. Release alone does not establish that the SDK enters light sleep.


### Stage 9.2 revision 3 — native host connection hint

ESP-IDF 6.1.1 already samples USB Serial/JTAG SOF activity on CPU0 and maintains its own `usb_serial_jtag` PM lock. The new CPU0 idle callback reads `usb_serial_jtag_is_connected()` in task context (not a tick ISR; the getter is not documented IRAM-safe), returns true so normal idle processing continues, and calls the existing nonblocking Main scheduler wake only when the cached connection changes. No periodic task, additional timer, new GPIO wake source or USB PM-lock changes. Main also compares the current cached value each pass and consumes a sticky coalesced hint. Hook registration failure warns and leaves PMU IRQ + normal fallback and Main comparisons intact. The SDK monitor reports a data host, not a standalone charger. If the chip is already in light sleep, the idle callback itself cannot wake it; PMU IRQ/other existing wake sources and the next SDK tick/owner pass must run. Actual reconnection latency and idle-hook overhead require target measurements. Main handles the hint through [AXP2101](AXP2101.md); neither the hint nor the SDK host bit overrides the PMU charging or shutdown decisions.


### Stage 9.2 revision 4 — controlled A/B test

System source and lock behavior are unchanged. The Main hardware coordinator records each successfully applied VBUS lock transition for PMU trace correlation. Test A keeps the 100 Hz RTOS tick and three-idle-tick (30 ms) minimum; Test B changes only the SDK idle threshold to two ticks (20 ms). Both retain native USB protection and the previous PMU/charger policies. The expected duration from the SDK callback is pre-overhead, not proof of actual sleep. Verify A before B and restore the saved `sdkconfig` value to three if reverting. Follow the [A/B measurement procedure](PowerDiagnostics.md).


### Historical Stage 9.2 revision 5 — corroborated VBUS removal

The earlier ADC/VINDPM criteria above describe historical revisions. Main now seeds the PMU with the initial SDK host observation. The PMU state machine supplies the application guard decision from acknowledged removal/insert IRQs, host status and corroborating fresh PMU reads. System lock implementation and independent SDK USB protection are unchanged. Acknowledged insertion or new host presence prevents release while status settles. Stale VINDPM may be ignored **only** by the light-sleep decision after corroborated removal; the original strict shutdown veto is retained. Revision 5 Test A hardware verified the guard policy; Test B now changes only the SDK threshold from 30 to 20 ms (100 Hz tick retained). The SDK configuration must match the test expectation in PowerDiagnostics Kconfig. No System source or lock changes in Test B. See [AXP2101](AXP2101.md) and [PowerDiagnostics](PowerDiagnostics.md).

### Stage 9.2 revision 6

System source, DFS/PM locks, SDK host monitoring and 100 Hz / 20 ms configuration are unchanged from the successful Revision 5 Test B. The PMU driver can now corroborate a battery-only cold boot, and the shutdown interlock is independently evaluated with fresh status/ADC and IRQ/host checks. System continues to consume only the sleep-guard decision. See [AXP2101](AXP2101.md).


### Stage 9.4 — SDK power-management fast path

Repository-owned hidden `MESHCORE_PM_FAST_PATH` in `hardware/System/Kconfig` defaults to y for ESP32-S3 with PM, tickless idle and light-sleep support. It selects SDK `PM_SLP_IRAM_OPT` and `PM_RTOS_IDLE_OPT` (the first also selects `ESP_TIMER_IN_IRAM`). The ESP-IDF 6.1.1 linker moves supported sleep/idle functions to IRAM, trading some internal RAM for less transition overhead. Selection is independent of the diagnostic collector; disabling diagnostics in cleanup does not disable the fast path. No new task, PM lock, frequency change, wake source, timing threshold, RTC oscillator calibration change or USB/PMU policy change. System.cpp remains byte-identical to the accepted baseline. See [test procedure and rollback](PowerDiagnostics.md#stage-94--sdk-pm-fast-path). Native IRAM fit, actual timing benefit and functional regression remain to be tested.
