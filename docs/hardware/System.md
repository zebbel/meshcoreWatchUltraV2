# System — CPU and sleep policy

[Manual home](../README.md) · [Section index](README.md)

[Task ownership](../TASKS.md) · [Source component](../../hardware/System/) · [Public header](../../hardware/System/include/System.h)

Configures ESP32-S3 dynamic frequency scaling and automatic light sleep; protects native USB operation when external power is present.

**Namespace:** `hardware::system` · **Include:** `#include "System.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Main |
| CPU | 80–240 MHz DFS; APB 80 MHz |
| USB | SDK USB Serial/JTAG protection plus VBUS/USB storage no-light-sleep lock |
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
| `bool usb_host_connected()` | Main-owned current cached host status from the selected controller. |
| `bool consume_usb_host_change(bool &connected)` | Main only; return a coalesced host change and always supply current cached selected-controller host status. |
| `void update_usb_power(bool valid, bool connected)` | Main only; update the PMU contribution to the USB sleep guard. No I2C. |
| `void set_usb_storage_guard(bool enabled)` | Main only; independent USB lifecycle sleep veto. |
| `void set_usb_storage_mode(bool enabled)` | Main only; select the TinyUSB host observation instead of native Serial/JTAG; selecting storage independently vetoes light sleep. |
| `void report_usb_storage_host(bool connected)` | TinyUSB task context; publish attach/detach observation and wake Main on change. |

## Public types and constants

No public custom structures or constants. Parameters are booleans: in `update_usb_power`, `valid` indicates a successful PMU status read; `connected` is supplied from `BatteryState::sleep_guard_required`, not the normal charger indication or the stricter shutdown flag. The boolean argument is a guard requirement, not proof of a physical connection.

## Operation, errors and power behavior

Requires SDK PM, tickless idle and USB Serial/JTAG connection protection. An invalid sample retains/acquires protection, not evidence that USB is unplugged. The lock is independent of other SDK/driver locks; releasing it does not guarantee sleep. Display sleep does not imply system light sleep. An ambiguous PMU input can keep this guard held without keeping the display awake. Active GPS and SD work may prevent light sleep. No deep-sleep substitution or power-off API here; use [PowerService](../services/PowerService.md).

The global maximum is 240 MHz and minimum 80 MHz. [LvglPort](../watch_ui/LvglPort.md) uses a scoped maximum-frequency lock for render and DMA drain. The ceiling applies to all tasks. The production SDK configuration uses `CONFIG_FREERTOS_HZ=100` and `CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP=2` (20 ms expected idle threshold). This is not a guaranteed sleep duration. Tickless idle and native USB protection remain enabled.

### Native USB monitoring and PMU guard

System's CPU0 idle hook reads the SDK's cached USB Serial/JTAG connection state and signals Main only on a change; Main also compares the state directly to recover if hook registration fails. No new task, I2C access or timer in the hook. Initial host state seeds the PMU driver. Native host presence is an independent veto; host absence alone cannot prove battery-only operation. Main forwards PMU `sleep_guard_required`, not the display charger indication or shutdown authorization. The existing lock is held for unknown power, guard-required samples, the USB storage lifecycle or while OTG may own the PHY. The idle hook skips native host observations during USB storage. Main then consumes TinyUSB attach/detach observations instead; neither a detach nor suspend alone proves physical cable removal. USB transport restores native routing without an enduring OTG PHY/PLL reference. See [USBStorageService](../services/USBStorageService.md). See [AXP2101](AXP2101.md) for retained IRQ/ADC corroboration, cold-start and settle policies. Keep the two independent USB protections. Use [PowerService](../services/PowerService.md) for graceful cutoff; System does not authorize shutdown.

### Production SDK power-management fast path

Repository-owned hidden `MESHCORE_PM_FAST_PATH` in `hardware/System/Kconfig` defaults to y on the ESP32-S3 with PM and tickless idle enabled; it selects `PM_SLP_IRAM_OPT` and `PM_RTOS_IDLE_OPT` (the first also selects `ESP_TIMER_IN_IRAM`). The saved configuration must enable all three; `System.cpp` rejects an unintended change to the accepted threshold or IRAM settings. SDK linker moves sleep/idle functions to IRAM.

### Sleep diagnostics

The saved configuration enables `PM_LIGHT_SLEEP_CALLBACKS` while `PM_PROFILING` and `ESP_TIMER_PROFILING` remain disabled. The [SleepDiagnosticsService](../services/SleepDiagnosticsService.md) registers callbacks only while requested and reads [project PM-lock accounting](../core/PowerLockDiagnostics.md); no SDK lock inventory or periodic diagnostic tick. System uses the usb_vbus wrapper for its existing guard. Ordinary transition and fault logs remain. See the [build guide](../DEVELOPMENT.md#required-sleep-configuration) for required SDK settings.
