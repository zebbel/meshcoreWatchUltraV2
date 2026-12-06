# MeshCore Watch Ultra V2

Native ESP-IDF firmware for the **LilyGO T-Watch Ultra (ESP32-S3)**, turning the smartwatch into a MeshCore LoRa communication device with a local graphical interface. The project combines a native MeshCore companion node, smartphone Bluetooth connectivity, persistent node configuration, GNSS, motion sensing and coordinated power management. The watch interface is built with LVGL and EEZ Studio; the application and generated screen design are user-owned.

Networking runs independently of the display and application task, so the radio can remain available while the display sleeps. This is a companion node, not a packet repeater. The firmware, application-controlled WatchUI framework and reference application are implemented. Display optimization and cleanup through Stage 8.16 are user-published. Stage 9 completes automatic light-sleep, USB and shutdown safety, BLE connection timing and SDK idle/sleep IRAM optimization. Stage 9.6 removes the temporary measurement infrastructure; native cleanup verification is pending.

## Features

- Native MeshCore protocol engine, private/channel messaging and Bluetooth companion protocol v14.
- Persistent identity in NVS and node settings, contacts and channels on SD; boot-local message history.
- 410 × 502 AMOLED display, touch, buttons, wrist detection and step counting.
- Dirty-region LVGL rendering in RGB565_SWAPPED, internal DMA pipeline, requested 80 MHz QSPI and bounded TE synchronization.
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

All default configuration is repository-owned; no custom command-line build parameters are necessary. For an existing Stage 9.4 checkout, perform the one-time [Stage 9.6 migration](docs/DEVELOPMENT.md#stage-96-migration-from-stage-94) before building. Do not erase NVS or format SD for routine builds.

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
| [Power optimization history](docs/hardware/PowerDiagnostics.md) | Archived Stage 9 experiments and native measurements (collector retired) |
| [WatchUI](docs/watch_ui/WatchUI.md) | Explicit display control, owner scheduling and application policy |
| [CO5300 driver](docs/hardware/CO5300.md) and [LVGL port](docs/watch_ui/LvglPort.md) | Current display transport, rendering, memory and diagnostics |
| [Input and gestures](docs/watch_ui/Input.md) | Source control, gesture arbitration, BOOT timing and wrist diagnostics |
| [Application timers](docs/watch_ui/Timers.md) | Shared timer pool and work-triggered EEZ refresh |
| [Application developer guide](docs/watch_ui/ApplicationDevelopment.md) | Safe APIs and practical examples |
| [Application flow](docs/watch_ui/ApplicationFlow.md) | Reference application behavior |
| [EEZ integration](docs/watch_ui/EEZ.md) | Designer/export ownership and generated UI integration |
| [Development and build](docs/DEVELOPMENT.md) | Dependencies, build, source delivery and conventions |
| [Roadmap](docs/ROADMAP.md) | Current milestones and next development step |
| [Development history](docs/history/README.md) | Decisions, original design records and validation evidence |
| [Stage 8 living specification](docs/WATCH_UI_STAGE8.md) | Approved WatchUI redesign, progress and recovery handover |
| [Framework regression](docs/watch_ui/Regression.md) and [display performance / cleanup](docs/history/DisplayPerformance.md) | Historical and current regression records, exact Stage 8.16 local deletions |

## Project status

Stages 1–8.16 are user-published. Stage 7 display sleep was corrected; Stage 8.5 battery wrist wake was confirmed with both BHI260AP FIFO interrupts enabled. The native Stage 8.14 dirty-region and TE tests passed, and the Stage 8.15 native boot requested 80 MHz QSPI without reported transport faults in the supplied test log. Optical long-term stability, actual electrical clock, RF/sensor behavior where deferred and power measurements remain unverified. Consult [validation](docs/history/Validation.md), the [living specification](docs/WATCH_UI_STAGE8.md) and [display history](docs/history/DisplayPerformance.md) rather than interpreting publication as exhaustive hardware acceptance.

Stage 8.16 removes obsolete display experiments; the user published it at `9b4ebf514e3aa41595f2ef12e0fa3940b492a750`. The Main logo remains user-owned EEZ test content; SD image loading is deferred. Stage 9.2 Revision 7 native hardware verification confirmed battery-only shutdown, charging protection, standalone charger detection, cold-boot light sleep and wake/communication functionality. Stage 9.3.1 negotiated 90 ms BLE on the test phone and reduced sleep wake frequency from 30.56/s to 10.90/s. Stage 9.4 native log showed 83.18% of the stationary window inside successful sleep calls, up from 81.46% with optimized BLE, with zero rejections or disconnections. All requested Stage 9.4 functional checks passed; the user published `7b04bd3d3abc08f94733c8e0b9f21c3270fa7e17`. These are diagnostic call-time proxies, not exact silicon residency or electrical consumption.

Stage 9.6 retires the temporary collector, A/B configuration, BOOT replay and SDK profiling, preserving accepted PMU safety, BLE timing, wake behavior, 100 Hz/20 ms tickless threshold and SDK IRAM optimization. It adds no new task, timer, layout or data schema. Native cleanup acceptance is pending. See [Roadmap](docs/ROADMAP.md), [System](docs/hardware/System.md) and [historical measurements](docs/hardware/PowerDiagnostics.md). The user skipped further charging/advertising investigations and battery-runtime/electrical measurements.
