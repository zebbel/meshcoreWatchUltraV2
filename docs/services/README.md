# Services reference

[Documentation home](../README.md) · [Task architecture](../TASKS.md)

Services run in Main. They implement policy rather than owning separate worker tasks. The GNSS hardware driver creates its worker only on demand. `services::init()` initializes TimeService, GPSService, PowerService and binds the MeshCore companion platform. `services::loop()` runs the time bridge before/after TimeService, forwards changed persisted GPS settings, runs GPSService and then PowerService.

| Service | Responsibility |
| --- | --- |
| [TimeService](TimeService.md) | UTC validity, RTC and GNSS/phone synchronization |
| [GPSService](GPSService.md) | Position acquisition, cache, temporary UI requests |
| [PowerService](PowerService.md) | Shutdown confirmation, coordination and diagnostics |

Use these service APIs rather than directly controlling their hardware from application code. [Services entry points](../../services/services/include/services.h).
