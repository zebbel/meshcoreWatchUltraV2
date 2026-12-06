# MeshCore Watch Ultra V2

Native ESP-IDF firmware for the **LilyGO T-Watch Ultra (ESP32-S3)**, turning the smartwatch into a MeshCore LoRa communication device with a local graphical interface. The project combines a native MeshCore companion node, smartphone Bluetooth connectivity, persistent node configuration, GNSS, motion sensing and coordinated power management. The watch interface is built with LVGL and EEZ Studio; the application and generated screen design are user-owned.

Networking runs independently of the display and application task, so the radio can remain available while the display sleeps. This is a companion node, not a packet repeater. The firmware, application-controlled WatchUI framework and reference application are implemented. Display optimization and cleanup through Stage 8.16 are user-published. Stage 9.1 adds battery-session diagnostics. Stage 9.2 corrects VBUS IRQ handling and separates light-sleep eligibility from the conservative shutdown veto.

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

All default configuration is repository-owned; no custom command-line build parameters are necessary. Do not erase NVS or format SD for routine builds.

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
| [Power diagnostics](docs/hardware/PowerDiagnostics.md) | Battery-session wake measurement and USB report procedure |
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

Stage 8.16 removes obsolete display experiment paths, defaults per-refresh timing logs to off and consolidates temporary stage READMEs. The user published cleanup at `9b4ebf514e3aa41595f2ef12e0fa3940b492a750`; separate native cleanup results have not been supplied. The Main logo is test content owned by the EEZ application; SD image loading is deferred until a real application needs it. Stage 9.1 implements [battery-session diagnostics](docs/hardware/PowerDiagnostics.md), starting with measurement rather than changes to working wake/radio behavior. Initial native build/startup passed but report capture failed. The revised Stage 9.1 collector separates the normal charger indication from the VBUS guard and supports repeatable BOOT replay; revised host checks passed. The revised native 60.06 s measurement showed the application guard held throughout with zero known light-sleep wakes. The user published Stage 9.1 at `f9a01fc13cc16376ba7ec6bde216ead390a6c01d`. Stage 9.2 native startup passed but the 385.01 s battery test remained fully guarded; the disconnected ADC returned 0x3FF5. The revised ADC policy released the guard for 114.95 s of a 159.18 s target window, but reported zero known wakes and 16,545 skipped sleep opportunities; USB charging recognition was delayed. Revision 3 latches PMU IRQ service requests, adds native host-edge refresh and bounded settle checks, and records the SDK expected-sleep histogram and on-demand profiles. Revision 3 native diagnostics passed, but the application guard was held for 99.66% of a 74.65 s window and all 4,810 sleep opportunities were shorter than 30 ms. Revision 4 Test A native logs confirmed persistent VINDPM during a valid removal/discharge sequence; the guard was released only 0.256 s out of 86.87 s. Revision 5 uses corroborated removal evidence to separate light-sleep eligibility from VINDPM while retaining insertion/USB/fault vetoes and the unchanged shutdown policy. Revision 5 Test A native build (ELF `4b63e7299`) confirmed guard release for 161.048718 s of a 162.076874 s window, with charging recognition restored; no successful or rejected light-sleep calls and 3,228,609 skipped evaluations at 30 ms. Revision 5 Test B now reduces the threshold to 20 ms while preserving all C++ sources, USB protection, shutdown and radio settings. Revision 5 Test B native validation achieved 67.45% stationary, 61.89% during MeshCore messaging and 55.50% during wrist/touch/button interaction (known sleep-call time, not measured current); communication and wake behavior were user-verified. Graceful shutdown failed. The user published Revision 5 Test B and the new EEZ Shutdown screen at `b2c6a87c71a567ac4526568e02dd62a5a3acb4b9`. Revision 6 retains 20 ms and integrates that generated screen through a registered `ShutdownScreen` controller, bounded cold-start corroboration and fresh dedicated shutdown checks. EEZ remains the sole owner of screen design; no generated source or tracked SDK configuration is replaced. Revision 6 native user test confirmed the EEZ prompt and successful shutdown after a USB cycle, but the cold-boot shutdown veto persisted. Revision 7 corrects that veto for corroborated cold-battery evidence, preserves fresh PMU/IRQ/host and rail checks, and distinguishes charger detection from uncertain or unreadable power status. Native Revision 7 verification confirmed graceful battery-only shutdown, charging protection, standalone wall charger operation and cold-boot light sleep (58.60% known call time over a 55.45 s startup-inclusive window; 1465 calls, zero rejections). Stage 9.2 functional acceptance is complete; the user skips Stage 9.2b (charging works normally) and electrical/battery-runtime measurements (removed from the roadmap). No direct electrical savings measured. Stage 9.3.1 adds connection timing diagnostics and a controlled A/B Bluetooth interval experiment; see [PowerDiagnostics](docs/hardware/PowerDiagnostics.md#stage-931--bluetooth-timing-experiment). Both retain Revision 7 safety and 20 ms sleep threshold. Native A/B confirmed 30 to 90 ms, 30.56 to 10.90 wakes/s and 68.19% to 81.46% known sleep-call time; messaging, contact loading, reconnect and wrist/touch/button passed. User published accepted Test B at `37c869504328f7aa0e69905de444dfe645692fa7` and skips 9.3.2 disconnected advertising. Stage 9.4 selects SDK light-sleep and RTOS idle IRAM optimizations through `hardware/System/Kconfig`; native verification and IRAM/heap tradeoff pending. See [Stage 9.4](docs/hardware/PowerDiagnostics.md#stage-94--sdk-pm-fast-path). No exact CPU residency or electrical savings measured.
