# Development roadmap

Current: user-published 4.7 baseline `bce0a6a`; 40/40 incremental target checks accepted, ordinary clean startup not separately observed. 4.7.4 is deferred and 4.8 was skipped by user decision. Stage 5.1–5.3 ordinary target startups confirmed; 5.4 position-cache integration implemented locally, target build pending. User deferred physical GPS checks because reception is unavailable at the PC. See [baseline](MeshCoreProductionBaseline.md) for recorded evidence and remaining physical checks.

| Stage | Scope and status |
|---|---|
| 1–2 | Repository, layered architecture, startup, EventBus, Scheduler — implemented |
| 3 | System/power, NVS, Board, AXP2101, XL9555, SX1262, SD, RTC, Bluetooth, GPS driver and TimeService foundations — implemented; remaining physical checks deferred |
| 4.1 | Native pinned MeshCore port — implemented |
| 4.2 | Owner task and public baseline — implemented |
| 4.3 | SX1262 adapter — implemented |
| 4.4 | Identity and persistent storage — implemented |
| 4.5 | Native BLE companion configuration — implemented |
| 4.6 | Full MeshCore protocol engine and messaging — published by user |
| 4.7 | Small extensible public application API — accepted and user-published |
| 4.8 | Headless application regression — skipped by user; unresolved scenarios handled when needed |
| 5 | GPS application integration — 5.1–5.3 startup confirmed, 5.4 implemented locally |
| 6 | Power management |
| 7 | LVGL, display and touch |
| 8 | Watch UI |

## Completed 4.6 work

4.6.1 passive native engine; 4.6.2 advertisements/discovery; 4.6.3 direct/channel messaging; 4.6.4 indexed volatile inbox; 4.6.5 smartphone synchronization; 4.6.6 advanced requests, scopes, data plane, CLI, local services, lifecycle and protocol audit; 4.6.7a architecture audit; 4.6.7b component restructuring; 4.6.7c permanent protocol v14; 4.6.7d integrated regression; 4.6.7e consolidated baseline and ordinary startup. The practical development gate reported 307 passed, zero failed; smartphone display of three messages confirmed. Ordinary pre-cleanup production boot succeeded. Final complete removal of first-party development-only source is a cleanup, not a feature or a release. Rebuild and confirm ordinary startup before proceeding.

## 4.7 — Public application API

Agreed scope: status, received-message history, delivery state and sending predefined texts to private contacts and channels. The UI owns templates and selection/confirmation. The smartphone continues to administer settings, contacts, channels and advanced functions. Preserve existing configuration APIs and companion behavior without expanding the watch-facing configuration surface. No new permanent tasks or persistent formats, no duplicate authoritative dataset. Future typed functions can reuse the same owner without exposing a BLE wire dispatcher.

| Increment | Scope | Status |
|---|---|---|
| 4.7.1 | Combined application status; reuse bounded contact/inbox access; opaque read-only channel recipients | Accepted: 10/10 target checks |
| 4.7.2 | Bounded asynchronous command IDs and correlated results | Accepted: 10/10 target checks, 40/40 commands |
| 4.7.3 | Local private/channel text submission and message delivery status; independent of Bluetooth | Accepted: 8/8 automatic, 2/2 RF (phone connected; channel remote receipt not proven) |
| 4.7.4 | Smartphone history of watch-originated messages | Deferred by user; no compatible v14 outgoing-history frame |
| 4.7.5 | Compact event hints and final public contract | Accepted: 10/10; real incoming channel record, matching identity and both BLE states |
| 4.7 cleanup | Remove sole temporary checker, consolidate docs | User-published at `bce0a6a`; ordinary startup not separately observed |

The single incremental WatchUI consumer has been removed in the published 4.7 tree. No old checker, external harness or new verification build mode is retained. See [MeshCoreApplicationAPI](MeshCoreApplicationAPI.md). Protocol v14's receive-message response frames have no documented outgoing-history direction field; do not encode outgoing private messages as incoming messages from their recipients. No outgoing history extension is included in 4.7. Revisit only when a compatible mechanism or app support is agreed. Existing incoming synchronization is unchanged.

## Stage 5 — GPS application integration

Agreed: disabled/periodic/continuous acquisition; phone controls persistent enable/interval; eligible cached positions may be shared; acquisition and sharing are independent; no automatic advertisements. GPSService and TimeService have independent named ownership of the existing MIA-M10Q worker. See [GPSService](GPSService.md).

| Increment | Scope | Status |
|---|---|---|
| 5.1 | Main-owned GPSService, mode scheduling, periodic timeout, driver fault/release handling | Ordinary startup confirmed; physical acquisition not yet exercised |
| 5.2 | Public position cache, age/validity, acquisition requests and event hints | Ordinary startup confirmed; physical acquisition not yet exercised |
| 5.3 | Smartphone GPS custom variables, authenticated local CLI and compatible persistence | Ordinary startup confirmed; physical controls and persistence unverified |
| 5.4 | Eligible position selection for existing advertisements and telemetry | Implemented locally; ordinary target build/startup pending |

No new permanent task, automatic RF or position broadcast. Practical functional checks only; production WatchUI remains unchanged. Cache validity, sharing and configuration instructions are defined in [GPSService](GPSService.md). Settings v4 reads prior v1–v3 files. After ordinary 5.4 startup, consolidate Stage 5 baseline before Stage 6. User deferred physical GPS, acquisition timing, phone settings, persistence and RF position sharing until normal outdoor use. No temporary checker or additional test milestone required.

## Deferred work

4.8 was explicitly skipped; Stage 4 is closed for development. Unverified scenarios remain unverified: concurrent workloads, local sends with Bluetooth fully disabled, target EventBus saturation with the current API, remote interoperability, physical storage recovery and prolonged stability. Investigate actual defects when observed rather than requiring another dedicated regression stage. Destructive identity/reset/bond deletion and hardware shutdown need separate authorization and suitable data backups. GPS application acquisition in Stage 5; actual sleep/wake, USB reconnect, battery and power behavior in Stage 6. Stage 7 introduces display/touch/LVGL; Stage 8 the real watch application. Earlier isolated or mocked checks are not proof of these physical cases. No repeat of removed isolated suites is a prerequisite unless a defect requires targeted external investigation.
