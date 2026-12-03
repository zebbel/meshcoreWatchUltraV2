# Buttons — Stage 6.3

Baseline `105dd8bcb07891fa7a6acc0aa5c94089d7228025`. User approved individual POWER press/release/long events (decision 1B) and events only (decision 2A). Main owns hardware operations. No added task, library, polling timer, persistent settings, UI logic or display action. Display wake and inactivity coordination belong to 6.6, including VBUS stay-awake. Existing power-on/forced power-off hardware configuration and MeshCore software shutdown path are preserved.

## Hardware

| Key | Hardware | Runtime and light-sleep source |
|---|---|---|
| BOOT | GPIO0, input pull-up, active low; ESP32-S3 boot strap | GPIO0 opposite-level IRQ/wake |
| POWER | AXP2101 PWRON active low | Existing GPIO7 low IRQ, PMU flags |

BOOT has 30 ms software debounce. Main reads on IRQ and one-shot debounce deadline, not periodic idle polling. The handler masks the GPIO IRQ and wakes Main. Main rearms runtime interrupt and sleep wake for the opposite of the raw sampled level (low while released, high while held). This avoids a continuously asserted wake source while held, including during debounce. ESP-IDF's GPIO wake API and runtime interrupt share the trigger register; do not combine ANYEDGE and level wake. The initial debounced level is a baseline without synthetic press. A pulse shorter than debounce, or one entirely between Main samples, can be missed; this is not a hardware edge recorder. GPIO0 is never driven as an output. A setup/rearm fault disables only BOOT IRQ/wake and marks its level unknown; POWER remains available. No automatic retry; explicit Main `init()` may recover.

POWER uses the existing AXP2101 owner, not a second bus/device/ISR. Registers 0x41 enable and 0x49 W1C status use masks 0x01 release, 0x02 press, 0x04 long, 0x08 short. IRQ is acknowledged before events. Existing short and VBUS event retries stay intact. The PMU determines long/short timing; the driver does not change power-on or power-off timing/configuration registers or generate a software shutdown. PMU hardware may cut power on a sufficiently long hold, so the UI must not assume a release or long notification will arrive before power-off. A held key does not itself hold GPIO7 low once the pending flags are acknowledged. Existing PMU bus/IRQ retry behavior remains unchanged on I2C failure.

References: [XPowersLib AXP2101 IRQ definitions](https://github.com/lewisxhe/XPowersLib/blob/master/src/XPowersParams.hpp), [AXP2101 implementation](https://github.com/lewisxhe/XPowersLib/blob/master/src/XPowersAXP2101.hpp), [ESP-IDF GPIO driver](https://github.com/espressif/esp-idf/blob/master/components/esp_driver_gpio/src/gpio.c). No third-party driver code copied.

## Public API

`hardware/Buttons/include/Buttons.h`:

- `esp_err_t init()` and `void loop()` are Main-only.
- `Status get_status()` is task-safe, no bus/GPIO access. Contains independent cached `boot` and `power` snapshots plus `boot_error`.
- `KeyState` contains `level_known`, `pressed`, per-kind 32-bit wrapping sequences (`press_sequence`, `release_sequence`, `short_sequence`, `long_sequence`), `dropped_events`, and `observed_at_us` (Main observation time, not physical edge time). BOOT only reports press and release; long/short sequences are POWER-only. These counts are boot-local observations, not absolute physical click counts.
- `pressed` is meaningful only if `level_known`. POWER has no sampled key level in this contract. At startup its level is unknown. A single observed edge establishes the inferred level; opposite edges latched together or a failed IRQ service invalidate it. A long/short flag alone does not fabricate edges or establish level.
- `ButtonPressed{ButtonId}`, `ButtonReleased{ButtonId}` for both keys; `ButtonLongPressed{ButtonId::power}` for PMU long classification; existing `PowerKeyShortPressed{}` preserved. New event alternative appended to existing `Event` variant. These are best-effort hints, not commands; use sequences to recover activity when EventBus is full. `dropped_events` counts rejected new hints. Short and charger retry retain existing behavior. When POWER edges coalesce, publication order is deterministic (press, long, release, legacy short separately) but does NOT establish actual chronology; consult snapshot validity. Avoid interpreting a coalesced sequence as an exact gesture. No events from ISR.

## Validation

Host checks compile the actual Buttons and AXP2101 translation units and EventBus with simulated GPIO/I2C/SDK. 509 assertions passed with address and undefined behavior sanitizers: debounce, idle/held wake polarity, PMU flags, W1C failure/retry, coalescence, EventBus full, legacy short retry, VBUS, BOOT fault isolation, unchanged PMU configuration and software power-off register semantics. Target build/startup and physical button/automatic light-sleep behavior remain unverified. No host checks included in the repository overlay. Expected ordinary startup log: `Buttons: Ready: BOOT GPIO0 active-low, debounce=30 ms, level wake; POWER via AXP2101 IRQ`. Display remains dark until 6.6 implements wake policy.
