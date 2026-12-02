# Startup barrier

Core initializes the persistent Startup event group before Scheduler/EventBus and any application workers. Main initializes all layers in order, then releases the barrier on the first Core loop. Workers call `startup::wait()` before owner-specific initialization; they must never block Main's foundation startup while waiting for that release. `startup::is_ready()` is the persistent readiness indication. `SystemReady` is a best-effort event, not the synchronization mechanism. Repeated release is harmless; no reset during ordinary runtime.

Critical Core/hardware foundation failures stop normal startup. MeshCore's own infrastructure/dataset/radio/BLE readiness is separate and visible through public status. TimeService initializes RTC and Services installs the companion platform bridge before Startup release. See [ARCHITECTURE](ARCHITECTURE.md) and [MeshCoreTask](MeshCoreTask.md).
