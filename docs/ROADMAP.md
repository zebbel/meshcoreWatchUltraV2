# Development roadmap

Current: 4.6 Full MeshCore protocol engine and messaging published. Production-only cleanup before 4.7. See [baseline](MeshCoreProductionBaseline.md) for evidence and deferred physical tests.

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
| 4.7 | Public application API — next |
| 4.8 | Headless application regression |
| 5 | GPS application integration |
| 6 | Power management |
| 7 | LVGL, display and touch |
| 8 | Watch UI |

## Completed 4.6 work

4.6.1 passive native engine; 4.6.2 advertisements/discovery; 4.6.3 direct/channel messaging; 4.6.4 indexed volatile inbox; 4.6.5 smartphone synchronization; 4.6.6 advanced requests, scopes, data plane, CLI, local services, lifecycle and protocol audit; 4.6.7a architecture audit; 4.6.7b component restructuring; 4.6.7c permanent protocol v14; 4.6.7d integrated regression; 4.6.7e consolidated baseline and ordinary startup. The practical development gate reported 307 passed, zero failed; smartphone display of three messages confirmed. Ordinary pre-cleanup production boot succeeded. Final complete removal of first-party development-only source is a cleanup, not a feature or a release. Rebuild and confirm ordinary startup before proceeding.

## Next: 4.7 public application API

Agree interface design first: coherent snapshots and collection revisions, bounded value-copy message/contact/channel access, command admission and correlated terminal results, event-loss recovery, access from Main/Services and future WatchUI. Keep one authoritative owner and the existing storage formats. No UI or second database in this milestone. Exact new APIs are not yet approved or implemented.

## Deferred work

4.8: ordinary headless operation, concurrent workloads, physical RF/ACK/remote repeater behavior, storage persistence under real activity and recovery, prolonged stability. Destructive identity/reset/bond deletion and hardware shutdown need separate authorization and suitable data backups. GPS application acquisition in Stage 5; actual sleep/wake, USB reconnect, battery and power behavior in Stage 6. Stage 7 introduces display/touch/LVGL; Stage 8 the real watch application. Earlier isolated or mocked checks are not proof of these physical cases. No repeat of removed isolated suites is a prerequisite unless a defect requires targeted external investigation.
