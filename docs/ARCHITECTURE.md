# Firmware architecture

Current design: target-accepted 4.7 application API on published 4.6 production baseline `84c696f`; the clean 4.7 overlay awaits ordinary target startup and publication. See [production baseline](MeshCoreProductionBaseline.md) for measured evidence and [decisions](DECISIONS.md) for constraints. Target ESP32-S3, ESP-IDF 6.1.1. No UI is implemented yet.

## Layers and dependencies

| Layer | Responsibility | Allowed dependencies |
|---|---|---|
| Core | Startup, Scheduler, EventBus | ESP-IDF |
| Hardware | Drivers, shared buses, IRQs, physical resource lifecycle | Core |
| MeshCore | Native port, one owner, protocol engine, storage, companion | Core, Hardware, pinned upstream |
| Services | RTC/system time and application-level acquisition policy | Core, Hardware, MeshCore |
| WatchUI | Future rendering/input/application UI | Lower layers |

Dependencies point down only. Hardware has no protocol dependency. `main/main.cpp` contains only layer initialization and loop calls. Each component registers its explicit sources and dependencies in CMake. Core, Hardware, MeshCore, Services and WatchUI are discovered from their existing layer directories. There is one application build, with no alternate entry point.

## Startup and tasks

Main initializes Core (Startup, Scheduler, EventBus), Hardware (System, NVS, board, AXP2101, XL9555), MeshCore, Services (including TimeService and companion platform bridge), then WatchUI. First Core loop releases the persistent Startup barrier. The loop order is Hardware, MeshCore, Services, WatchUI, Core. Core dispatches events and sleeps at the end of each pass. The MeshCore worker waits for the barrier before initializing its own resources; Main must never wait for a worker that is blocked on Startup. Optional peripherals are started only by consumers; RTC belongs to TimeService, SX1262 and BLE to MeshCore, SD is requested on demand.

| Application task | Ownership |
|---|---|
| Main | Layer lifecycle, AXP2101 IRQ processing, TimeService, EventBus and Scheduler |
| MeshCore | Permanent unpinned worker, priority 5, static 16 KiB stack; all mutable mesh/protocol state |
| GPS | On demand, priority 4, 5120-byte stack, core 1 for UART IRQ allocation/free affinity |
| WatchUI | Future dedicated UI owner; not yet created |

SDK/NimBLE internal tasks are not additional application owners. No arbitrary CPU pinning, polling loops or per-feature workers. GPS is the documented driver-specific affinity exception.

## Scheduling and communication

All elapsed-time deadlines use monotonic microseconds, not wall-clock UTC. Main collects absolute deadlines in Scheduler each pass and waits on a binary semaphore until work or earliest deadline. ISR notifications use the designated ISR-safe wake mechanism; no ISR publishes events or calls blocking driver APIs. MeshCore uses its own task notification and deadline calculation, not Main's scheduler wait. Queue before notify, and recheck work before sleep. Bounded immediate work yields a tick when necessary. See [SCHEDULER](SCHEDULER.md), [STARTUP](STARTUP.md) and [MeshCoreTask](MeshCoreTask.md).

Pull current state through synchronized value-copy getters. Commands request changes from the owner, not through an event-as-RPC mechanism. A queue acceptance result is not command completion. Main owns subscription registry and event dispatch. EventBus has 64 value slots, 32 subscriptions, at most 16 dispatches/pass and a 32-byte maximum event object. Events are occurrence hints; reject/count full queues, never block or invoke callbacks under publisher locks. Consumers must recover from lost/coalesced events using current snapshots and revisions. No borrowed pointers or secrets in public event payloads.

## Hardware boundaries

Board owns I2C0, SPI2, global GPIO ISR service and a shared compound-SPI gate. Drivers register their devices and own their interrupt handlers, state, cleanup and necessary power guards. Acquire the Board gate before the SDK SPI bus lock. SD session owns an exclusive filesystem interval; do not call another SPI driver or wait on a different task from inside it. AXP2101 owns PMU registers and IRQ, cached battery and rails. XL9555 owns named expander functions. System configures DFS 80–160 MHz, automatic light sleep and VBUS protection. Keep USB/light-sleep safeguards and SDK configuration intact. Optional GPS UART work holds its own no-light-sleep guard while active. Physical power and wake behavior are not inferred from configuration alone.

## MeshCore internals

- `MeshCorePort`: pinned native MeshCore and Monocypher, compatibility adapters, radio, entropy/DRBG and crypto. No Arduino runtime. See [MeshCorePort](MeshCorePort.md).
- `MeshCoreEngine`: one BaseChatMesh dataset, packet pool, advertisement caches, text/binary/CLI repositories, routing and security policy. Separate translation units for lifecycle, receive, dataset, messaging, sync, scope, advanced and data. See [MeshCoreEngine](MeshCoreEngine.md).
- `MeshCoreCompanion`: one authenticated session and serialized response machine. Command families identity, contacts, settings, messaging and advanced. Hardware Bluetooth owns GAP and transport; native owner executes all protocol operations. See [MeshCoreCompanion](MeshCoreCompanion.md).
- `MeshCoreStorage`: validation, explicit disk codecs, NVS identity/preferences/reset intent, SD lifetime and dirty batches. No second authoritative contact database. See [MeshCoreStorage](MeshCoreStorage.md).
- `meshcore/meshcore`: `MeshCoreTask.cpp` worker and lifetime, `MeshCoreCommands.cpp` command dispatch, `MeshCoreSnapshots.cpp` published state, `MeshCoreCompanionHost.cpp` callback binding, `MeshCoreLifecycle.cpp` lifecycle orchestration. All share one Runtime.

Runtime is explicitly allocated in PSRAM, no internal fallback. State mutex in internal RAM protects bounded copies/mutations; do not hold it across RF, filesystem, NVS, BLE waits or callbacks into other tasks. Owner queue capacity 16 and budget 4. Native RX budget 4, 20 ms pending-only engine service when upstream work requires it; no permanent fast polling. Historical production and incremental target memory measurements are in the baseline; clean 4.7 heap measurements are pending. Preserve capacity 400 contacts, 40 channels, 32 packets, 128 advertisement paths, 128 signed adverts, 1000 text messages, 64 binary and 32 CLI records. Forwarding is disabled; final native CAD is mandatory.

## Application boundary

Use `MeshCoreApp.h`, not upstream `MeshCore.h` or a case-conflicting application header. Existing getters return sanitized value copies, with revisions for mutable collections and bounded message pages (max 16). Contacts are dense by current revision; channel slots are stable. State/identity readiness is distinct from dataset startup completion and individual radio/BLE success. `SystemReady` and `MeshCoreReady` do not substitute for checking current state. Watch read state, companion synchronization and new-message notification counts are independent. See [MeshCoreInbox](MeshCoreInbox.md) and [MeshCoreSync](MeshCoreSync.md). 4.7 is deliberately limited to status, reading messages and sending UI-defined predefined messages to private contacts/channels. The smartphone remains the administration interface. 4.7.1 adds `get_application_status()` and `get_channel_recipient()`; use the existing bounded contact and inbox getters. `ApplicationStatus` copies published subsystem samples plus current protected collection/inbox information under one mutex; sampling ages can differ. The owner derives opaque channel conversation IDs on channel revision changes outside the mutex, and atomically publishes a bounded, non-secret PSRAM projection. The projection is not a second authoritative channel store; stale revisions reject reads. 4.7.2 adds optional tracked inbox submissions and a 32-entry PSRAM command result ledger. The same FIFO and state mutex atomically admit commands and reserve IDs; pending results cannot be evicted. Actual owner execution publishes a terminal outcome, independent of legacy latest-operation snapshots. 4.7.3 submits copied text and a full private key or opaque channel identity through the same bounded FIFO. The owner resolves the current native recipient, generates a unique native timestamp, queues a real packet and correlates the execution result with its inbox ID. Watch-originated sends use the saved default flood scope and update normal message delivery state without a BLE send-confirmation transaction. The new origin field is volatile, not a wire or disk-format change. Outgoing smartphone history (4.7.4) is deferred by user decision; no fake receive frames, protocol changes or retransmission. 4.7.5 adds `MeshCoreStateChanged`, `MeshCoreDataChanged` and `MeshCoreCommandCompleted` to the existing EventBus. State/data hints are coalesced once per owner publication pass, excluding ordinary signal/traffic and transient TX/RX changes. Command completion hints follow terminal ledger publication, never RF delivery. The combined status exposes event attempt revisions, latest recorded tracked ID and individual drop counters. Consumers refresh from authoritative getters on activation/resume and ordinary updates even if all notifications are missed. No extra production wake, task or mailbox. WatchUI is an ordinary empty coordinator until the graphical UI stage; no development-only consumer or owner verification hooks are retained in the production overlay. See [MeshCoreApplicationAPI](MeshCoreApplicationAPI.md).

## Persistence and lifecycle

NVS stores 96-byte native identity, device preferences and the reset journal, plus hardware-owned bond/security records. SD stores node settings, contacts and channels, first-dirty batch interval 1800 s; RAM is authoritative once loaded. No silent defaults for malformed existing files. Successful SD load and release precede independent LoRa/BLE startup attempts. Missing/failed dataset requires explicit reload. Dirty writes defer around active native packets, ACK/request windows and pending RX; failed writes/release are surfaced, not silently discarded. Normal writes are not transactional. Messages remain volatile. Sensitive operations use authenticated local BLE, owner preflight and lifecycle freeze; reset is card-bound and preserves unrelated data. See [MeshCoreResetLifecycle](MeshCoreResetLifecycle.md).
