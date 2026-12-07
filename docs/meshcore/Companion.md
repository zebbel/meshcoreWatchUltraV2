# Smartphone companion protocol

[MeshCore](README.md) · [Bluetooth hardware](../hardware/Bluetooth.md) · [Source](../../meshcore/MeshCoreCompanion/)

The native binary companion advertises protocol v14. Hardware Bluetooth owns GAP/GATT/security, host and queues; MeshCore owner runs CompanionProtocol and BleTransportAdapter. One authenticated/encrypted/bonded/subscribed session, coherent generations, strict command-ID/length/content/permissions/state checks. Serialize responses and contact stream; no truncate-to-MTU. Device query 82 B; app-target version selects compatibility layouts. Queue/host submission is not app persistence. Session changes clear stale frame/signing/scope/waiting state.

```mermaid
flowchart TD
P["Smartphone"] --> B["Authenticated BLE GATT"]
B --> Q["Bounded RX/TX transport"]
Q --> C["CompanionProtocol in MeshCore owner"]
C --> S["Identity / contacts / settings"]
C --> M["Messaging / advanced / data"]
C --> T["Platform callbacks UTC / GPS / telemetry"]
C --> L["Local lifecycle authorization"]
```

## Command families and details

| Family | Reference |
| --- | --- |
| Full command IDs, lengths, layouts, errors | [Protocol conformance table](../MeshCoreProtocolConformance.md) |
| Native companion implementation | [Companion contract](../MeshCoreCompanion.md) |
| Message sync and waiting | [Sync](../MeshCoreSync.md) |
| Advanced requests, signed adverts and trace | [Advanced](../MeshCoreAdvanced.md) |
| Raw, binary and statistics | [Data plane](../MeshCoreDataPlane.md) |
| Local CLI and authorized lifecycle | [Local services](../MeshCoreLocalServices.md), [reset lifecycle](../MeshCoreResetLifecycle.md) |
| Remote CLI restrictions | [Remote CLI](../MeshCoreRemoteCLI.md) |
| GPS custom variables, local GPS CLI, source/sharing | [Current GPSService](../services/GPSService.md), [detailed GPS contract](../GPSService.md) |

Phone remains administration interface. Fixed PIN 0 automatic, otherwise six-digit 100000–999999; persisted policy latched at reboot. Never log PIN, credentials or private payloads. Wire channel key 16 B; reject unsupported 32-byte wire input rather than truncate. Settings mutate owner RAM then dirty save; NVS explicit commit. Time commands routed through Main TimeService and actual response. GPS acquisition settings independent from position source and sharing. Stage 10.4 adds authenticated local `gps`, `gps fix`, `gps once`, `gps once -s`, `gps period` and `gps sync` through the existing native Services bridge. Fix/status replies are bounded copies; queued requests are not completion. No GPS CLI command is newly allowed over remote RF. Existing v14 custom variables, legacy source-selection alias, wire layouts and sharing gates are unchanged. No repeater, arbitrary packet injection or unbounded buffering. Stage 7 authenticated local poweroff routes through PowerService; USB/unknown-power refusal, queued acceptance distinct from physical shutdown. No remote destructive command path. Actual pairing/reconnect and broad remote interoperability remain deferred.


### Local BLE CLI framing (Stage 10.4a)

Local command 66 accepts raw text or text with exactly one optional trailing NUL; embedded NUL/control characters and invalid lengths are rejected. Remote CLI rules are unchanged. Response 29 remains text without a wire terminator. Official Android CLI replies were confirmed working after the compatibility update. Temporary frame metadata diagnostics have been removed; normal logging remains unchanged.
