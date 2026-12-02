# MeshCore owner task

`meshcore/meshcore` provides the application-facing component. `MeshCoreTask.cpp` creates the single unpinned worker (priority 5, static 16 KiB stack), allocates Runtime in PSRAM and waits for Startup before seeding/initializing. No internal-heap fallback. The owner performs reset recovery before identity load, then loads device preferences and the SD dataset. The dataset is authoritative once loaded. Successful load and release allow independent radio and BLE startup; errors remain separately visible.

## Source responsibilities

| File | Ownership |
|---|---|
| `MeshCoreTask.cpp` | Lifetime, worker loop, lock, admission, wake and wait |
| `MeshCoreCommands.cpp` | Command dispatch and actual result/revision |
| `MeshCoreSnapshots.cpp` | Bounded value-copy publication |
| `MeshCoreCompanionHost.cpp` | Companion callbacks to owner services |
| `MeshCoreLifecycle.cpp` | Freeze, prepare, release, reset/reboot/shutdown and recovery |
| `OwnerInternal.h` | Private Runtime, command and owner declarations |
| `meshcore.cpp` / `include/MeshCoreApp.h` | Application entry and public value APIs |

## Execution

Copy command into a 16-entry FIFO under state mutex; check `ready`, loaded-state restrictions and lifecycle admission. Full returns `ESP_ERR_NO_MEM`; invalid state returns `ESP_ERR_INVALID_STATE`. Increment acceptance/rejection counters, unlock, then notify the worker on acceptance. Process at most four commands per pass. Service engine and companion even with mailbox backlog. Use native receive budget four and 20 ms pending-only service for upstream packet work. Process expiry and due safe storage batches. Recompute absolute next deadline and wait on task notification; yield when bounded work remains. No idle polling or additional owner. The default notification slot belongs to owner wake.

## Public contract

`Status.state` distinguishes off/waiting/initializing/ready/fault. `ready` is infrastructure/identity readiness, not proof of network availability. `runtime_ready` / `is_ready()` describes dataset loaded and startup attempts completed; actual radio and companion readiness have separate getters. Missing/unavailable SD requires explicit reload. No hot replacement of a loaded dataset. Snapshot locking protects short bounded reads and mutations; no hardware I/O or callbacks while held. Contacts are dense by revision, channels stable by slot, message pages limited to 16. Stale revision rejects reads rather than returning mixed data. Return independent copies, never upstream pointers or secrets. Command acceptance and execution differ; latest operation status/revision is not a correlated result queue. 4.7 will define the final consumer contract without duplicating owner state. See [MeshCoreInbox](MeshCoreInbox.md) and [EVENTBUS](EVENTBUS.md).
