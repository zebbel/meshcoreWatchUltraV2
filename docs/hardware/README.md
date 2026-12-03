# Hardware reference

[Documentation home](../README.md) · [Task ownership](../TASKS.md)

Drivers expose hardware-level operations; application callers should use the owner/service API unless a getter is explicitly task-safe. No ISR may call blocking I/O. See individual headers for exact declarations.

| Driver | Purpose | Ownership |
| --- | --- | --- |
| [Board](Board.md) | Owns the shared I2C/SPI infrastructure, GPIO ISR service and central T-Watch Ultra pin definitions | Main initializes; task-context drivers use shared handles |
| [System](System.md) | Configures ESP32-S3 dynamic frequency scaling and automatic light sleep; protects native USB operation when external power is present | Main |
| [AXP2101](AXP2101.md) | Owns power rails, battery/fuel-gauge readings, external-power detection, POWER key interrupts and the final hardware power-off request | Main init/loop; serialized task-context rail operations |
| [XL9555](XL9555.md) | Controls named board signals for display gating, touch reset, haptic enable, SD detect and LoRa antenna selection | Main initialization; serialized task-context operations by peripheral owners |
| [CO5300](CO5300.md) | Controls initialization, blank wake, RGB565 transfers, brightness and controller sleep for the 410 × 502 panel | Main init before Startup; exclusively WatchUI afterward (including status) |
| [CST9217](CST9217.md) | Reads touch-controller reports and publishes a primary pointer snapshot and touch event hints | Main init/loop; task-safe requests and cached reads |
| [Buttons](Buttons.md) | Provides one cached interface to the BOOT GPIO and the PMU-classified POWER key; it does not choose UI actions | Main init/loop; cached task-safe status |
| [BHI260AP](BHI260AP.md) | Runs Bosch Klio firmware in the sensor hub RAM and exposes independent virtual motion sensors, cached steps and optional one-shot vector samples | Main init/loop; task-safe requests/snapshots |
| [SX1262](SX1262.md) | Implements native LoRa device commands, receive/transmit, channel activity detection and radio diagnostics; MeshCore owns the protocol, packet pool and RF scheduling | Single MeshCore worker; init binds caller until shutdown |
| [SD](SD.md) | Manages named ownership of the removable FAT filesystem and exclusive filesystem sessions on shared SPI2 | Task-context named consumers; MeshCoreStorage is ordinary consumer |
| [MIA_M10Q](MIA_M10Q.md) | Manages an on-demand GNSS UART worker with independent named consumers for UTC and position | On-demand GPS task; callers use task-context request/release and snapshots |
| [PCF85063A](PCF85063A.md) | Provides checked UTC calendar read/write and RTC availability | TimeService in Main; serialized task-context I/O |
| [NVS](NVS.md) | Wraps ESP-IDF NVS partitions/namespaces with checked task-context reads/writes, explicit commit and handle cleanup | Main foundation init; callers own handles/namespaces |
| [MCUTemperature](MCUTemperature.md) | Provides an on-demand internal MCU temperature conversion for the current single consumer (MeshCore through the Services platform bridge) | Single task-context consumer; currently MeshCore |
| [Bluetooth](Bluetooth.md) | Owns native NimBLE lifecycle, GAP/GATT, security, service registration and bounded transport queues; does not execute the MeshCore companion protocol | Hardware Bluetooth host plus task-context named consumers; MeshCore owns companion protocol |

## Hardware connectivity

```mermaid
flowchart TD
B["ESP32-S3"]
B --> I["I2C0 SDA3 SCL2"]
I --> P["AXP2101 0x34"]
I --> E["XL9555 0x20"]
I --> T["CST9217 / CST9220 0x1A"]
I --> M["BHI260AP 0x28"]
I --> R["PCF85063A 0x51"]
B --> S["SPI2"]
S --> L["SX1262 CS36"]
S --> D["SD CS21"]
B --> Q["SPI3 QSPI"]
Q --> C["CO5300 AMOLED"]
B --> U["UART1"]
U --> G["MIA-M10Q"]
B --> W["GPIO0 BOOT"]
B --> N["Native BLE / NVS / temperature"]
```

NFC, audio and haptic-related pins are reserved/controlled where documented; no standalone NFC, audio or haptic-pattern driver is implemented. Refer to [Board](Board.md) for pin map and [AXP2101](AXP2101.md) for rail map. Historical driver pages remain at their original paths and are indexed under [history](../history/README.md); the new pages describe the Stage 7 baseline.
