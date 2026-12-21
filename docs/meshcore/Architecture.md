# MeshCore architecture

[Manual home](../README.md) · [Section index](README.md)

[MeshCore](README.md) · [Task owner](../TASKS.md) · [Public API](ApplicationAPI.md)

`meshcore/meshcore` provides the application facade and the single unpinned worker. Priority 5, static 16 KiB stack, Runtime explicitly allocated in PSRAM with no internal fallback. Startup recovery and identity validation precede dataset load and independent RF/BLE startup attempts. `meshcore::loop()` is currently empty in Main.

```mermaid
flowchart TD
U["WatchApplication"] --> A["MeshCoreApp facade"]
A --> Q["16-entry command FIFO / result ledger"]
Q --> O["MeshCore owner"]
O --> E["NativeEngine / BaseChatMesh"]
O --> S["Store / NVS / SD"]
O --> P["CompanionProtocol"]
E --> R["RadioAdapter / SX1262"]
P --> B["BleTransportAdapter / Bluetooth"]
O --> V["Bounded value snapshots"]
V --> A
O --> N["EventBus hints / Scheduler wake"]
```

## Source responsibilities

| Source | Role |
| --- | --- |
| [meshcore.cpp](../../meshcore/meshcore/meshcore.cpp) | Application-facing facade |
| [MeshCoreTask.cpp](../../meshcore/meshcore/MeshCoreTask.cpp) | Worker lifetime, scheduling, queue admission, state lock |
| [MeshCoreCommands.cpp](../../meshcore/meshcore/MeshCoreCommands.cpp) | Execute owner commands and dataset operations |
| [MeshCoreSnapshots.cpp](../../meshcore/meshcore/MeshCoreSnapshots.cpp) | Published value snapshots and event hints |
| [MeshCoreCompanionHost.cpp](../../meshcore/meshcore/MeshCoreCompanionHost.cpp) | Bind protocol callbacks to owner |
| [MeshCoreLifecycle.cpp](../../meshcore/meshcore/MeshCoreLifecycle.cpp) | Controlled reboot/import/reset and safe preflight |
| [MeshCorePower.cpp](../../meshcore/meshcore/MeshCorePower.cpp) | Drain/quiesce/cancel handshake |
| [MeshCorePort](../../meshcore/MeshCorePort/) | Native adapters and pinned upstream integration |
| [MeshCoreEngine](../../meshcore/MeshCoreEngine/) | Native engine and repositories |
| [MeshCoreStorage](../../meshcore/MeshCoreStorage/) | Store, codecs and validation |
| [MeshCoreCompanion](../../meshcore/MeshCoreCompanion/) | Native phone protocol |

## Admission and completion

Copy command into a 16-entry FIFO under state lock. Process at most four commands per owner pass, service native engine and companion even with backlog. Admission may fail for invalid state, unloaded dataset, lifecycle freeze, full FIFO/result ledger. State lock protects bounded data copies/updates, never I/O. Use actual result revision/command ledger; no inference from queue acceptance. `State::ready` does not mean LoRa or BLE success. Missing SD requires explicit initial reload; no hot replacement of loaded dataset.

## PowerService handshake (internal owner coordination)

[MeshCorePower.h](../../meshcore/meshcore/include/MeshCorePower.h) — namespace `meshcore::power`:

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t begin(int64_t deadline_us)` | Main only; freeze admission atomically, set absolute drain deadline. Existing owner drains accepted work. |
| `void cancel(esp_err_t reason)` | Main only; asynchronous cancellation and restoration of previously active radio/companion. |
| `Status get_status()` | Synchronized snapshot of preparation/recovery result. |

`Phase : uint8_t`: idle, draining, quiescent, failed. `Status` contains phase, error, recovery_error. No direct PMU call from MeshCore. Worker waits for existing native packet/ACK/request and companion response/time/contact stream work, flushes dirty state, stops RF/BLE and parks. On cancellation restore previous active resources where possible. Reboot/import/reset arbitration remains in existing owner lifecycle; do not invoke during coordinated drain. [PowerService](../services/PowerService.md) owns final interlocks.
