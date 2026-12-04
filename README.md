# MeshCore Watch Ultra V2

Native ESP-IDF firmware for the **LilyGO T-Watch Ultra (ESP32-S3)**, turning the smartwatch into a MeshCore LoRa communication device with a local graphical interface. The project combines a native MeshCore companion node, smartphone Bluetooth connectivity, persistent node configuration, GNSS, motion sensing and coordinated power management. The watch interface is built with LVGL and EEZ Studio; the application and generated screen design are user-owned.

Networking runs independently of the display and application task, so the radio can remain available while the display sleeps. This is a companion node, not a packet repeater. The firmware and application-controlled WatchUI framework are implemented. Stage 8.7 closes framework documentation and regression; Stage 8.8 will build a reference watch application from user-specified behavior.

## Features

- Native MeshCore protocol engine, private/channel messaging and Bluetooth companion protocol v14.
- Persistent identity in NVS and node settings, contacts and channels on SD; boot-local message history.
- 410 × 502 AMOLED display, touch, buttons, wrist detection and step counting.
- GNSS position service and RTC-backed UTC synchronization.
- Automatic light sleep, display inactivity policy, USB protection and coordinated shutdown.
- Separate WatchUI owner for user-designed EEZ screens and application code.

## Build and flash

| Requirement | Configuration |
| --- | --- |
| Board | LilyGO T-Watch Ultra / ESP32-S3 |
| SDK | ESP-IDF 6.1.1 |
| Graphics | LVGL 9.5.0, EEZ Studio without Flow |
| Display dependency | espressif/esp_lcd_co5300 2.2.0 |
| Native dependencies | Pinned MeshCore, Monocypher and Bosch SensorAPI Git submodules |

Use a Git checkout with the recorded submodule links, the existing `sdkconfig` and `dependencies.lock`, and an ESP-IDF terminal. CMake initializes missing registered submodules automatically and corrects clean outdated ones to their recorded revisions. Managed IDF packages may need initial network access. See the [build guide](docs/DEVELOPMENT.md) for the font settings and dependency safeguards.

```powershell
idf.py build
idf.py flash monitor
```

Do not erase NVS or format SD for routine builds.

## Documentation

| Section | Contents |
| --- | --- |
| [Documentation home](docs/README.md) | Complete reference index |
| [Firmware architecture](docs/ARCHITECTURE.md) | Layers, startup, normal execution, data and power flow |
| [Tasks and shared resources](docs/TASKS.md) | Task ownership, communication, priorities, locks and interference |
| [Hardware reference](docs/hardware/README.md) | Every hardware component, wiring, APIs and error handling |
| [Core reference](docs/core/README.md) | Startup, Scheduler and EventBus |
| [MeshCore reference](docs/meshcore/README.md) | Protocol engine, storage, companion and public application API |
| [Services](docs/services/README.md) | Time, GPS and coordinated power management |
| [WatchUI](docs/watch_ui/WatchUI.md) | Explicit display control, owner scheduling and application policy |
| [Input and gestures](docs/watch_ui/Input.md) | Source control, gesture arbitration, BOOT timing and wrist diagnostics |
| [Application timers](docs/watch_ui/Timers.md) | Shared timer pool and work-triggered EEZ refresh |
| [Stage 8 living specification](docs/WATCH_UI_STAGE8.md) | Approved WatchUI redesign, progress and recovery handover |
| [Application developer guide](docs/watch_ui/ApplicationDevelopment.md) | Safe APIs and practical Stage 8 examples |
| [Stage 8 regression and cleanup](docs/watch_ui/Regression.md) | Verified baseline, audit, regression scope, deletion and outstanding checks |
| [EEZ integration](docs/watch_ui/EEZ.md) | Designer/export ownership and generated UI integration |
| [Development and build](docs/DEVELOPMENT.md) | Dependencies, build, source delivery and conventions |
| [Development history](docs/history/README.md) | Roadmap, decisions, prior design records and validation evidence |

## Project status

Stages 1–7 are accepted for development and published at `ac206a8` (3 December 2026). Native compilation/startup, display output at Stage 6 and Stage 7 PMU configuration readback were observed. Extended physical testing was explicitly deferred; see [validation status](docs/history/Validation.md). The user confirmed the Stage 7 display-sleep correction and published it at `5d0255e`. Stage 8.1 framework foundation is native-build/startup verified and user-published at `fc94648`, with the pre-existing wrist-wake issue recorded. Stage 8.2 event system is native-build/startup verified and user-published at `c972ea3`. Stage 8.3 application timers and work-triggered EEZ refresh are native-build/startup verified and user-published at `4adefb4`. Stage 8.4 implements [screen classes, navigation, lifecycle, screen timers and subscriptions](docs/watch_ui/Screens.md); native build/startup verified and user-published at `c0c1ae1`. Stage 8.5 implements [input and gestures](docs/watch_ui/Input.md), per-contact capture and verified held-wake forwarding; host checks and native startup passed; the identity remap and both FIFO interrupts restore battery wrist wake, user-published `d7adbf3`. Stage 8.6 initial application migration passed native startup and user functional acceptance; published `4344224`. Stage 8.7 documentation/cleanup and host regression delivered, native cleanup build and publication pending. Stage 8.8 is the reference application; Stage 9 measures and optimizes CPU wakes and power. See the [living specification](docs/WATCH_UI_STAGE8.md). No claim is made that every physical behavior or protocol interaction has been validated.
