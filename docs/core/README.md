# Core infrastructure

[Manual home](../README.md)

[Tasks](../TASKS.md)

| Component | Purpose |
| --- | --- |
| [Startup](Startup.md) | Persistent initialization barrier |
| [Scheduler](Scheduler.md) | Main wake and deadline scheduling |
| [PowerLockDiagnostics](PowerLockDiagnostics.md) | Project-owned PM-lock timing and live reference counts |
| [EventBus](EventBus.md) | Typed bounded notification queue |

Main calls `core::init()` once and `core::loop()` at the end of each pass ([core.h](../../core/core/include/core.h)). `init()` initializes Startup, Scheduler and EventBus. `loop()` releases Startup on first pass, dispatches events and waits. Worker tasks have independent waits. No separate Core task.
