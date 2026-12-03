# Native BLE companion

`MeshCoreCompanion` implements the authenticated native binary companion protocol; it is not the Bluetooth controller. Hardware Bluetooth owns registration/GAP/bond/security and actual frame queues. The MeshCore owner owns `CompanionProtocol`, `BleTransportAdapter` and the bound host callbacks. No second application worker, duplicate data store or blocking Main service.

| File | Command family / role |
|---|---|
| `CompanionProtocol.cpp` | Session, parse gate, response/push submission and timeouts |
| `CompanionIdentity.cpp` | APP_START, DEVICE_QUERY, signing, identity, PIN, local lifecycle/CLI |
| `CompanionContacts.cpp` | Contact streaming, CRUD, signed adverts and path |
| `CompanionSettings.cpp` | Node/radio/channel/scope/time/telemetry settings |
| `CompanionMessaging.cpp` | Send text, synchronization and waiting |
| `CompanionAdvanced.cpp` | Delegated advanced/data/statistics commands |
| `CompanionWire.h`, `include/` | Wire encoding, state and transport contract |

The actual advertised protocol is **14**, identification `native-v2/4.6.7c`, not an upstream impersonation or release bump. DEVICE_QUERY response is always 82 bytes. The independent app-target byte still chooses older/newer message and login layouts and GPS variable behavior. Strict known-ID/length gate followed by content, permissions and owner state validation. See [full command table](MeshCoreProtocolConformance.md).

## Session behavior

Require authenticated/encrypted/bonded subscribed link. One response submission machine, bounded queues and frame sizes, actual host-submission counters. Session-generation changes and APP_START reset unsafe local signing/request/scope/waiting state. Never treat queued or submitted BLE notification as app persistence. A failed transfer cannot commit a different record; retain unresolved data subject to capacity. No truncate-to-MTU behavior. Serialize contact streaming ahead of later commands; abort on dataset revision change, preserve requested lastmod lower bound. Command responses and confirmations precede best-effort discovery/advanced/raw pushes. Real frame/status error and drop counters remain.

## Settings and security

Local settings mutate the owner's RAM and schedule durable batch. Device preferences and identity have explicit NVS commit semantics. Radio/BLE startup independently follows loaded dataset. Time commands go through Services to TimeService, with actual result before response. Fixed PIN stored (0 automatic, otherwise 100000–999999), latched at reboot. Authenticated local export/import/signing/reset/shutdown only; no secrets printed. Channel wire key is 128-bit, reject unsupported 256-bit wire input instead of truncating. 5.3 supports persisted GPS enable, interval and separate source selection via custom variables 40/41 and authenticated local CLI 66. `gps` for app target >=14 reports configured enable, not instantaneous rail power; older app targets keep the historical source alias. See [GPSService](GPSService.md) for wire and CLI syntax, limits and persistence. Neither enable nor interval changes sharing permission. No forwarding, noise-floor measurement or unsupported hardware controls.

See [Bluetooth](Bluetooth.md), [MeshCoreLocalServices](MeshCoreLocalServices.md), [MeshCoreSync](MeshCoreSync.md), and [MeshCoreResetLifecycle](MeshCoreResetLifecycle.md).

## Position selection (5.4)

Explicit self-advertisements and self-advert export use the same source selector and require enabled position sharing. The Services platform callback receives current owner settings and reads an eligible GPSService position, without requesting a fix. Stale/unavailable GPS or a mismatched applied acquisition policy returns no position, never a fallback to manual coordinates. Authenticated APP_START can still read manually configured coordinates when manual source is selected, regardless of sharing, but GPS-source self-information requires sharing. Local and remote telemetry retain their existing gates; the LPP GPS record requires valid altitude, so manual or 2D positions without altitude remain omitted. No protocol layout or command-ID changes, no automatic adverts. See [GPSService](GPSService.md) and [protocol](MeshCoreProtocolConformance.md).
