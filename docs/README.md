# Firmware documentation

[Project README](../README.md) · [Architecture](ARCHITECTURE.md) · [Task reference](TASKS.md) · [Roadmap](ROADMAP.md)

This is the current-behavior reference following user-published Stage 8.16 (`9b4ebf5`) and the Stage 9.1 measurement overlay. The initial diagnostics passed native startup but did not produce the expected report. Revised diagnostics passed host checks; revised native build and physical measurements are pending. Public API pages refer to the real source headers. Read the owner and calling-context rules before using a function. When a call is asynchronous, its acceptance result is not completion. Historical records preserve earlier decisions and test evidence; prefer the organized current references when older instructions differ.

## Start here

| Topic | Where to read |
| --- | --- |
| Overall firmware | [Architecture](ARCHITECTURE.md) |
| Tasks, scheduling, shared resources | [Tasks](TASKS.md) |
| Hardware and all public driver interfaces | [Hardware index](hardware/README.md) |
| Display driver and render path | [CO5300](hardware/CO5300.md), [LvglPort](watch_ui/LvglPort.md) |
| CPU and sleep policy | [System](hardware/System.md) |
| Startup, scheduling and typed events | [Core index](core/README.md) |
| Network, data, companion, node APIs | [MeshCore index](meshcore/README.md) |
| UTC, position and power policy | [Services index](services/README.md) |
| Battery-session wake and sleep diagnostics | [PowerDiagnostics](hardware/PowerDiagnostics.md) |
| UI owner and explicit display control | [WatchUI](watch_ui/WatchUI.md) |
| UI event subscriptions and recovery | [UI events](watch_ui/Events.md), [Bluetooth events](watch_ui/BluetoothEvents.md) |
| Application timers / EEZ refresh | [Timers](watch_ui/Timers.md) |
| Source controls, raw input, gesture arbitration | [Input](watch_ui/Input.md) |
| Screen classes, navigation, lifecycle | [Screens](watch_ui/Screens.md) |
| Stage 8 requirements and progress | [Living specification](WATCH_UI_STAGE8.md) |
| Framework and display closeout | [Framework regression (8.7)](watch_ui/Regression.md), [Display performance and cleanup (8.9–8.16)](history/DisplayPerformance.md) |
| Writing the actual application | [Application guide](watch_ui/ApplicationDevelopment.md), [Application flow](watch_ui/ApplicationFlow.md) |
| EEZ exports and LVGL | [EEZ](watch_ui/EEZ.md) |
| Build and maintenance | [Development](DEVELOPMENT.md) |
| Scope, decisions and tested vs deferred | [History](history/README.md), [Roadmap](ROADMAP.md) |

## Documentation conventions

- Flowchart arrows represent calls, dependencies or explicitly labeled messages, not unrestricted mutual ownership.
- Task-safe getters return copies; read validity, revision, generation and timestamp fields before using data.
- Synchronous hardware calls may block on locks/bus operations. Do not execute them from ISRs or from UI callbacks unless the documented owner contract permits it.
- `ESP_OK` on a mailbox/queue API means accepted. Check the subsequent snapshot/result. `ESP_OK` from an I/O API is not proof of a physical effect such as light output, RF delivery or power removal.
- Unless explicitly UTC, time/deadline fields ending `_us` use monotonic microseconds; negative sentinel values are documented per API.
- Examples are caller-context snippets, not alternative firmware entry points or test modes.
