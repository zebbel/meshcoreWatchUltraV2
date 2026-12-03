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
| GPS custom variables and source/sharing | [Detailed GPS contract](../GPSService.md) |

Phone remains administration interface. Fixed PIN 0 automatic, otherwise six-digit 100000–999999; persisted policy latched at reboot. Never log PIN, credentials or private payloads. Wire channel key 16 B; reject unsupported 32-byte wire input rather than truncate. Settings mutate owner RAM then dirty save; NVS explicit commit. Time commands routed through Main TimeService and actual response. GPS acquisition settings independent from position source and sharing. No repeater, arbitrary packet injection or unbounded buffering. Stage 7 authenticated local poweroff routes through PowerService; USB/unknown-power refusal, queued acceptance distinct from physical shutdown. No remote destructive command path. Actual pairing/reconnect and broad remote interoperability remain deferred.
