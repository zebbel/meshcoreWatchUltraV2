# Native MeshCore engine

One `NativeEngine` owns one native BaseChatMesh dataset, native packet pool, repository and protocol state inside the PSRAM Runtime. NativeEngine implements the Store dataset interface. Contact/channel storage and upstream state must never become separate authoritative copies. Companion only: no forwarding or repeater role. Explicit requested TX uses the actual upstream builder/Dispatcher and native final CAD.

| Source | Responsibility |
|---|---|
| `MeshCoreEngine.cpp` | Construction, preparation, activation, service and status |
| `EngineReceive.cpp` | Native radio view, bounded actual RX, envelope/decrypted validation, receive callbacks |
| `EngineDataset.cpp` | Native contacts/channels, adverts, discovery and data access |
| `EngineMessaging.cpp` | Direct/group send and receive, ACK/delivery state, inbox |
| `EngineSync.cpp` | Oldest eligible selection and completion across repositories |
| `EngineScope.cpp` | Scoped origin floods and scope selection |
| `EngineAdvanced.cpp` | Requests, responses, trace, keepalive, transient peer |
| `EngineData.cpp` | Raw/control/group data and statistics |
| `PacketPool.cpp`, `EngineInternal.h`, `include/` | Bounded native ownership and shared internal helpers |

## Bounded state

400 contacts, 40 stable channels, 32 native packets, 128 advertisement paths, 128 original signed advertisements, 32 best-effort discovery events, 1000 text records, 64 binary records, 32 CLI records, 16 connection entries and one outstanding advanced request/result. Counters expose errors, duplicates, evictions, pool occupancy and actual blocked TX. No persistent message history. Whole public identity key is authoritative; ambiguous six-byte prefixes are rejected. PacketPool retains native ownership from allocation through Dispatcher terminal result; do not free an active packet from a cancellation path.

## Advertisements and routing

Native validated envelope, signed advertisement payload and upstream crypto. Discovery follows configured auto-add/manual policy, hop/type flags, newest timestamp and overwrite policy; explicit import checks full original signature, rejects self/old data and preserves existing contact settings where applicable. Paths and original signed adverts are bounded volatile caches; path learning updates real contacts and marks dirty storage. Discovery queue is best effort; companion contact list remains authoritative. Share/export require original signed data for peers, not reconstructed signatures. Self advert includes only approved valid shared position. See [MeshCoreAdvanced](MeshCoreAdvanced.md).

RX validates header/path/hash size, native payload envelope and content before dispatch. Unsupported semantic payloads are not interpreted. Log actual raw RF through bounded authenticated data pushes, not serial private payloads. RSSI/SNR belong to each packet and are cleared when reused. Native delay `(pow(base, 0.85-score)-1)*airtime` is bounded 0..32000 ms; zero configuration gives immediate processing. Delayed packets also count as busy. Native RX budget four and pending-only service interval 20 ms; IRQ/deadlines drive work, no idle fast poll.

## Origin flood scope

Saved scope contains name31/key16; no default when empty. Authenticated session override can select explicit scope, reset to saved scope or select unscoped. Overrides are volatile and cleared on session reset/disconnect. Use upstream transport-code computation for eligible origin flood packets; direct routes unchanged. Self advert and local application-originated text sends use saved scope; the phone session override is neither inherited by local sends nor cleared by them. Complete explicit raw packet command preserves supplied transport codes. Scope is not a substitute for end-to-end cryptographic authentication.

See [messaging](MeshCoreMessaging.md), [sync](MeshCoreSync.md), [data plane](MeshCoreDataPlane.md), [advanced](MeshCoreAdvanced.md), [remote CLI](MeshCoreRemoteCLI.md) and [protocol](MeshCoreProtocolConformance.md).
