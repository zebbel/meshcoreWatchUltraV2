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
| [MeshCorePower.cpp](../../meshcore/meshcore/MeshCorePower.cpp) | Shared shutdown and USB suspension/resume handshake |
| [MeshCorePort](../../meshcore/MeshCorePort/) | Native adapters and pinned upstream integration |
| [MeshCoreEngine](../../meshcore/MeshCoreEngine/) | Native engine and repositories |
| [MeshCoreStorage](../../meshcore/MeshCoreStorage/) | Store, codecs and validation |
| [MeshCoreCompanion](../../meshcore/MeshCoreCompanion/) | Native phone protocol |

## Admission and completion

Copy command into a 16-entry FIFO under state lock. Process at most four commands per owner pass, service native engine and companion even with backlog. Admission may fail for invalid state, unloaded dataset, lifecycle freeze, full FIFO/result ledger. State lock protects bounded data copies/updates, never I/O. Use actual result revision/command ledger; no inference from queue acceptance. `State::ready` does not mean LoRa or BLE success. Missing SD requires explicit initial reload; no hot replacement of loaded dataset.

## Coordinated owner lifecycle

[MeshCorePower.h](../../meshcore/meshcore/include/MeshCorePower.h) — namespace `meshcore::power`:

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t begin(int64_t deadline_us)` | Main only; freeze admission atomically, set absolute drain deadline. Existing owner drains accepted work. |
| `void cancel(esp_err_t reason)` | Main only; asynchronous **shutdown-only** cancellation and restoration of previously active radio/companion. |
| `esp_err_t suspend_for_usb(int64_t deadline_us)` | Main only; start reversible USB preparation. ESP_OK means accepted; wait for USB purpose and quiescent phase. |
| `esp_err_t resume_from_usb()` | Main only; request cancellation of a pending USB drain, or resume a suspended owner after USB has released raw SD access. ESP_OK means accepted; inspect status for the outcome. |
| `bool usb_storage_active()` | Task-safe; true for USB-purpose draining, quiescent and resuming. |
| `Status get_status()` | Synchronized snapshot of preparation/recovery result. |

`Phase : uint8_t`: idle, draining, quiescent, failed, resuming. `Purpose : uint8_t`: none, shutdown, usb_storage. `Status` contains phase, error, recovery_error and purpose. No direct PMU call from MeshCore. Worker waits for existing native packet/ACK/request and companion response/time/contact stream work, flushes dirty state, stops RF/BLE and parks. On cancellation restore previous active resources where possible. Reboot/import/reset arbitration remains in existing owner lifecycle; do not invoke during coordinated drain. [PowerService](../services/PowerService.md) owns final shutdown interlocks.

### USB storage suspension

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Draining: suspend_for_usb accepted
    Draining --> Quiescent: drain, flush, stop RF/BLE, SD off
    Draining --> Idle: cancel before handoff; restore
    Draining --> Failed: preparation/timeout failure
    Quiescent --> Resuming: resume_from_usb accepted
    Resuming --> Quiescent: SD verification/cleanup refused
    Resuming --> Idle: same card verified, RF/BLE restored
    Resuming --> Failed: card verified, peripheral recovery failed
    Failed --> Draining: new explicitly requested preparation
```

The Main coordinator must not start USB preparation during an active PowerService shutdown transaction, including recovery. MeshCore admits at most one coordinated purpose. USB preparation requires a loaded dataset and known card serial. It freezes new commands and companion admissions, lets accepted work drain, flushes any dirty files, rejects outstanding/shared resource ownership, stops previously active RF/BLE and publishes quiescent atomically with the cancellation check. There is no new worker or periodic polling. The owner performs no routine engine/companion/storage service while parked. Shutdown and reboot paths do not run while USB owns the suspension.

Only the Main USB coordinator may take raw SD ownership after observing USB-purpose quiescent with a successful preparation. Raw ownership itself is still acquired separately through [SD](../hardware/SD.md); the handoff is not a storage reservation. A concurrent filesystem consumer causes the raw request to fail safely. Compare its returned card serial with the loaded dataset's serial before exposing the card. Do not start a new raw request while recovery is in progress or after a resume attempt has failed.

Stop host submissions, ensure safe ejection and drain pending USB I/O, then release raw SD ownership **before** requesting resume. The owner mounts the filesystem without formatting, compares the original card serial and releases its filesystem request. No data are reloaded or written by verification. Missing, changed, busy or faulted SD storage (including cleanup failure) retains quiescent phase and the error; RF/BLE and admission remain suspended. After resolving the SD issue, explicitly retry resume. A successful verification restores only RF/BLE that were active before suspension, then clears the lifecycle freeze. Partial peripheral restoration is reported in recovery_error and ends USB suspension; regular control is available for peripheral recovery.

Cancelling before handoff with `resume_from_usb()` restores the previous RF/BLE state without a card handoff. Successful recovery returns to idle (purpose none); failed preparation/recovery reports failed with the original purpose. The UI can keep operating; settings load/save and normal shutdown are refused while USB suspension is active. The RAM dataset, identity and inbox are retained; BLE transport sessions must reconnect. PC-side edits to MeshCore files are unsupported and not detected by a serial check. The coordinator does not itself configure USB or resume automatically on cable events.
