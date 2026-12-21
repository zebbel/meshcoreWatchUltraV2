# MeshCore Watch Ultra V2

Native ESP-IDF firmware for the **LilyGO T-Watch Ultra (ESP32-S3)**. A MeshCore LoRa companion node with Bluetooth smartphone connectivity, persistent identity and node data, a local LVGL/EEZ interface, GNSS, motion sensing and coordinated power management. The radio remains available independently of display sleep. This is a companion, not a repeater.

## Features

- Native MeshCore protocol engine, private/channel messaging and BLE companion protocol v14.
- NVS identity and device preferences, SD node dataset, boot-local message history.
- 410 × 502 AMOLED, touchscreen, BOOT/POWER keys, wrist wake and daily steps.
- GNSS disabled, periodic, continuous and powered on-demand modes; RTC-backed UTC.
- Automatic light sleep, application-controlled display policy, battery/USB safety and graceful shutdown.
- On-watch sleep and application PM-lock diagnostics when enabled.

## Build and flash

Use a genuine Git checkout, ESP-IDF **6.1.1**, the recorded submodule revisions, saved SDK configuration and dependency lock. Graphics uses LVGL **9.5.0** and a Flow-disabled EEZ Studio export; CO5300 component **2.2.0**.

```sh
idf.py build
idf.py flash monitor
```

See the [development and build guide](docs/DEVELOPMENT.md) for SDK requirements, dependency checks and validation. Do not erase NVS or format SD for routine firmware updates.

## Firmware manual

| Topic | Reference |
| --- | --- |
| Start here | [Firmware manual](docs/README.md) |
| Usage and screen behavior | [Application flow](docs/watch_ui/ApplicationFlow.md) |
| Build, flash and development | [Development](docs/DEVELOPMENT.md) |
| Layers and ownership | [Architecture](docs/ARCHITECTURE.md) · [Tasks](docs/TASKS.md) |
| Hardware and API | [Hardware](docs/hardware/README.md) |
| Core infrastructure | [Core](docs/core/README.md) |
| MeshCore, messages and smartphone commands | [MeshCore](docs/meshcore/README.md) |
| GPS, time, shutdown and diagnostics | [Services](docs/services/README.md) |
| UI, EEZ and application programming | [WatchUI](docs/watch_ui/README.md) |
