# EventBus

One shared task-safe typed FIFO. Capacity 64 events, 32 subscriptions, at most 16 dispatched per Main pass, event object at most 32 bytes. `Events.h` defines the trivially-copyable event variant and `EventBus.h` the public API. Initialization and subscription registry belong to Main. Publishers may run in other tasks, not ISR. Publication copies the value under the short internal critical section and wakes Main after unlocking. A full queue rejects the newest publication, increments `rejected_full` and leaves queued events intact.

Callbacks run on Main outside publisher/queue locks; registry is evaluated at dispatch time. No recursive dispatch or subscription mutation within callbacks. Events published by callbacks are handled on a later pass. Use bounded callbacks; no filesystem, radio, long waits or UI rendering. Unsubscribe with the returned handle. Runtime statistics remain available.

`SystemReady` and `MeshCoreReady` are one-time occurrence hints; use Startup and MeshCore readiness getters as the authoritative state. Hardware publishes charger state transitions and decoded short POWER press. AXP2101 has its own pending/retry policy. MeshCore stages up to 16 message IDs, publishes `MessageReceived{uint64_t message_id}` and coalesces `MessageInboxChanged{uint32_t revision}`. A dropped or coalesced event is not a lost record: consumers read current state/revision and bounded copies. Drop counters remain visible. UI events are not invented before their consumers exist. See [MeshCoreInbox](MeshCoreInbox.md) and [ARCHITECTURE](ARCHITECTURE.md).

## Application events (4.7.5)

| Event | Payload | Meaning |
|---|---|---|
| `MeshCoreStateChanged` | `uint32_t revision` | Relevant published runtime/radio/BLE/storage/recipient-readiness transition |
| `MeshCoreDataChanged` | `uint32_t revision` | Contact/channel/settings collection revision changed |
| `MeshCoreCommandCompleted` | `uint64_t command_id` | Terminal tracked owner execution recorded |

State and data notifications coalesce at owner publication boundaries. They carry attempt revisions, not atomic versions of every independently published subsystem. The data hint does not carry a slot, record or operation result; read `ApplicationStatus.storage` for authoritative individual revisions. State events exclude ordinary packet counters, signal samples and transmitting/receiving toggles. Tracked completions are one attempted event per recorded result; admission, untracked commands, phone commands and RF ACKs do not generate these completion events. A command ID may expire before the handler reads its result. Existing inbox hints remain the delivery/change mechanism.

`ApplicationStatus.events` exposes `state_revision`, `data_revision`, `last_completed_command`, and three per-kind drop counters. The last completed ID is set under the mutex together with the result, before publication. EventBus rejection leaves the cursor/revisions and current state authoritative, with no automatic retry. An event does not guarantee that the matching snapshot still exists; use latest snapshots and revision-checked page/recipient getters. Refresh on UI activation/resume, on hints, and on ordinary consumer update passes even if no hint arrived. Reconcile outstanding IDs individually; an expired result is unknown, never evidence of a failed send or permission to resend automatically. Handlers set dirty flags or copy bounded values; only Main registers/unregisters outside callbacks. No additional producer task, queue or periodic wake. See [MeshCoreApplicationAPI](MeshCoreApplicationAPI.md).

## GPS application hints (5.2)

`GpsStatusChanged{uint32_t revision}` is a coalesced hint for relevant GPSService configuration, effective mode, ownership, acquisition phase, receiver state/error or position validity transitions. `GpsFixAcquired{}` and `GpsFixLost{}` indicate transitions between usable (live/cached) and unusable (unavailable/stale) service positions, not individual physical receiver fixes. Position samples increment the separate position revision without a new status event for each sample. No coordinates in event payloads. Service publishes its current copy before attempting events, counts drops separately, and does not retry rejected hints. Read `services::gps_service::get_status()` on activation/resume and normal refresh; age is recomputed at read time. See [GPSService](GPSService.md).
