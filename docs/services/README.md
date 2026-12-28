# Services reference

[Manual home](../README.md)

[Task architecture](../TASKS.md)

Services coordinate policy in Main. USB storage uses temporary transition work and TinyUSB-owned tasks only while needed. The GNSS hardware driver creates its worker only on demand. `services::init()` initializes TimeService, GPSService, PowerService, USBStorageService, SleepDiagnosticsService and binds the MeshCore companion platform. `services::loop()` runs the time bridge before/after TimeService, forwards changed persisted GPS settings, runs GPSService, PowerService, USBStorageService and SleepDiagnosticsService.

| Service | Responsibility |
| --- | --- |
| [TimeService](TimeService.md) | UTC validity, RTC and GNSS/phone synchronization |
| [GPSService](GPSService.md) | Position acquisition, cache, one-shot requests and live-view demand |
| [PowerService](PowerService.md) | Shutdown confirmation and coordination |
| [USBStorageService](USBStorageService.md) | Writable PC SD access, USB controller switching and reversible MeshCore suspension |
| [SleepDiagnosticsService](SleepDiagnosticsService.md) | Opt-in sleep windows, wake causes and project lock measurements |

Use these service APIs rather than directly controlling their hardware from application code. [Services entry points](../../services/services/include/services.h).
