# Development roadmap

Current: 4.7 Public application API implemented and target-accepted (40/40 checks). The production cleanup overlay is prepared on the published 4.6 baseline `84c696f`; ordinary clean build/startup and publication are pending. 4.7.4 is deferred. See [baseline](MeshCoreProductionBaseline.md) for recorded evidence and remaining physical checks.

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
| 4.7 | Small extensible public application API — accepted; production rebuild pending |
| 4.8 | Headless application regression — next after ordinary clean startup |
| 5 | GPS application integration |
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
| 4.7 cleanup | Remove sole temporary checker, consolidate docs, ordinary clean build/startup | Cleanup overlay prepared; ordinary build/startup pending |

The single incremental WatchUI consumer has been removed in the production cleanup overlay. No old checker, external harness or new verification build mode is retained. See [MeshCoreApplicationAPI](MeshCoreApplicationAPI.md). Protocol v14's receive-message response frames have no documented outgoing-history direction field; do not encode outgoing private messages as incoming messages from their recipients. No outgoing history extension is included in 4.7. Revisit only when a compatible mechanism or app support is agreed. Existing incoming synchronization is unchanged.

## Deferred work

4.8: ordinary headless operation, concurrent workloads, local sends with Bluetooth fully disabled, actual target EventBus saturation and recovery, remaining physical RF/ACK/remote repeater behavior, storage persistence under real activity and recovery, prolonged stability. Destructive identity/reset/bond deletion and hardware shutdown need separate authorization and suitable data backups. GPS application acquisition in Stage 5; actual sleep/wake, USB reconnect, battery and power behavior in Stage 6. Stage 7 introduces display/touch/LVGL; Stage 8 the real watch application. Earlier isolated or mocked checks are not proof of these physical cases. No repeat of removed isolated suites is a prerequisite unless a defect requires targeted external investigation.
