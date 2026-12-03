# Board — shared buses and pin map

[Hardware reference](README.md) · [Task ownership](../TASKS.md) · [Source component](../../hardware/board/) · [Public header](../../hardware/board/include/Board.h)

Owns the shared I2C/SPI infrastructure, GPIO ISR service and central T-Watch Ultra pin definitions. Individual drivers register their own devices and handlers.

**Namespace:** `hardware::board` · **Include:** `#include "Board.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Main initializes; task-context drivers use shared handles |
| I2C0 | SDA GPIO3, SCL GPIO2 |
| SPI2 | MOSI 34, MISO 33, SCK 35; DMA, 4096-byte maximum transfer |
| Task | None; no polling |

## Dependencies and control flow

```mermaid
flowchart TD
A["Main startup"] --> B["Board init"]
B --> I["I2C0 master"]
B --> S["SPI2 master and gate"]
B --> G["Shared GPIO ISR service"]
I --> P["PMU / expander / touch / RTC / motion"]
S --> R["SX1262 and SD"]
G --> H["Driver IRQ handlers"]
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main only before any peripheral initialization; required foundation. |
| `i2c_master_bus_handle_t i2c_bus()` | Return the shared I2C master handle; drivers add their own devices. |
| `spi_host_device_t spi_host()` | Return the shared SPI host (SPI2). |
| `bool spi_lock(uint32_t timeout_ticks)` | Acquire the compound-SPI gate in task context; timeout in FreeRTOS ticks. False means not acquired. |
| `void spi_unlock()` | Release on the same task after a successful lock. |

## Public types and constants

`pins` contains `gpio_num_t` constants. `expander` contains `uint8_t` linear XL9555 pin indices, not ESP32 GPIO numbers.

| Group | Names and GPIOs |
| --- | --- |
| Shared I2C | `i2c_sda=3`, `i2c_scl=2` |
| Shared SPI | `spi_mosi=34`, `spi_miso=33`, `spi_sck=35` |
| LoRa | `lora_cs=36`, `lora_rst=47`, `lora_busy=48`, `lora_dio1=14` |
| SD / NFC | `sd_cs=21`, `nfc_cs=4`, `nfc_irq=5` |
| Display | `display_cs=41`, `display_sck=40`, `display_d0=38`, `display_d1=39`, `display_d2=42`, `display_d3=45`, `display_rst=37` (not driven by CO5300), `display_te=6` (unused) |
| IRQ / button | `touch_irq=12`, `pmu_irq=7`, `rtc_irq=1`, `motion_irq=8`, `boot_button=0` |
| GPS | `gps_tx=43`, `gps_rx=44`, `gps_pps=13` (unused) |
| Audio | `mic_clk=17`, `mic_data=18`, `i2s_bclk=9`, `i2s_wclk=10`, `i2s_dout=11` (reserved, no audio driver) |
| USB | `usb_dm=19`, `usb_dp=20` |
| Expander | `haptic_en=6`, `display_en=7`, `touch_rst=8`, `sd_detect=10`, `lora_rf_sw=11` |

## Operation, errors and power behavior

Acquire the Board gate before an SDK SPI bus lock; release in reverse. No recursive Board gate entry and no other SPI access while holding an SD session. I2C drivers use driver-local serialization for compound operations. The board does not create or poll all peripherals; SPI3 belongs exclusively to the display. Never reinstall the global ISR service from another component.

## Usage

Application code should use higher-level services. A new SPI driver uses `spi_lock(timeout_ticks)` before acquiring the SDK bus lock, checks the result, and releases both in reverse order. Do not hold the gate while waiting for another task.


Historical design and validation: [BOARD.md](../BOARD.md).
