# Firmware manual

[Project home](../README.md)

This manual describes the firmware, user-visible behavior and public interfaces. Links to component headers and implementation files let you inspect the exact contracts. All paths are relative to the repository.

## Use and develop

| Topic | Read this |
| --- | --- |
| Watch operation and navigation | [Application flow](watch_ui/ApplicationFlow.md) |
| Setup, build, flash and regression checks | [Development](DEVELOPMENT.md) |
| Watch preferences on SD | [Application settings](watch_ui/ApplicationSettings.md) |
| Smartphone administration | [Companion protocol](meshcore/Companion.md) |
| GNSS modes and CLI | [GPSService](services/GPSService.md) |
| Sleep diagnostics and guard measurements | [SleepDiagnosticsService](services/SleepDiagnosticsService.md) |
| USB storage service and safe SD ownership | [USBStorageService](services/USBStorageService.md) |
| Power-off and recovery | [Shutdown workflow](watch_ui/ShutdownWorkflow.md) |

## Firmware reference

| Section | Contents |
| --- | --- |
| [Architecture](ARCHITECTURE.md) | Components, startup, data paths and power modes |
| [Tasks](TASKS.md) | Execution owners, queues, shared resources and synchronization |
| [Core](core/README.md) | Startup, Scheduler, EventBus and project PM-lock accounting |
| [Hardware](hardware/README.md) | Board pin map and individual drivers |
| [MeshCore](meshcore/README.md) | Native engine, application API, storage, messaging and BLE protocol |
| [Services](services/README.md) | Time, GPS, power, USB storage and sleep diagnostics |
| [WatchUI](watch_ui/README.md) | Application, EEZ, display, input, screen lifecycle, timers and events |

## Reading the API references

The header and source are authoritative. Unless specified as task-safe, call a function only on its owning task. Acceptance of an asynchronous request is not completion; inspect the corresponding status or result. Event hints can coalesce or drop: reconcile with value-copy getters. Deadline and age values use monotonic microseconds unless stated otherwise.
