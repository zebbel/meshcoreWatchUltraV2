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

### Fractional timezone and BLE name (Stage 10.5)

Authenticated local CLI `get tz.offset` / `set tz.offset <decimal-hours>` support −12 through +14 in exact quarter-hour steps: `5.5`, `5.75`, `-3.5`. Odd quarters print two decimal places, others one. Invalid or non-quarter input fails without rounding. Existing authorized remote read remains; remote setter is restricted. This is the MeshCore preference, not RTC/system UTC or the separate user-owned watch display timezone/DST policy.

`get ble.name` reports the saved effective advertising name. `set ble.name MyWatch` persists a custom name; bare `set ble.name` restores the generated `MeshCore Watch-<identity suffix>` name. Accept valid UTF-8 up to 29 bytes, reject controls/reserved punctuation/all-space/overlength values. Save only when storage-safe and no pending radio IRQ; success means committed, not applied to active GAP. The saved name is latched at reboot, without changing node name, identity, pairing PIN/bonds, UUIDs, connection policy or power behavior. No remote BLE-name commands. See [storage](Storage.md) for v1/v2 migration and downgrade limitation. Client advertising-name display and existing-bond reconnect require native acceptance testing.


### Telemetry subscriptions (Stage 10.6)

The pinned MeshCore v1.19.0 [repeater source](https://github.com/meshcore-dev/MeshCore/blob/a2921870ce519bc05db29e1a8aa6d717ba19624c/examples/simple_repeater/MyMesh.cpp) implements subscription requests and threshold-based telemetry pushes. The matching [upstream companion](https://github.com/meshcore-dev/MeshCore/blob/a2921870ce519bc05db29e1a8aa6d717ba19624c/examples/companion_radio/MyMesh.cpp) forwards these through the existing generic binary-response mechanism. The native watch already has this mechanism; Stage 10.6 adds host regression coverage, not another subscription manager or a wire extension. Protocol v14, normal on-demand telemetry, existing BLE/radio behavior and privacy settings are unchanged.

**Ownership.** The client (phone or other authenticated companion client) logs in to the repeater, requests a subscription, renews or unsubscribes explicitly, tracks distinct tags and interprets telemetry. The repeater enforces access (read-only role or higher), scope, threshold and expiration. No automatic subscription, renewal, telemetry polling, extra task or persistent subscription state on the watch. Existing login keepalives continue unchanged. Upstream defaults are a 60-second sensor read interval and at most 3600-second subscription duration; a particular repeater build may differ. A push is generated when a monitored value changes more than its threshold, not necessarily every interval. A compatible scope and transport keys must be available on the repeater. This is repeater support, not a guarantee of room-server or official Android UI support.

#### Wire contract for an authenticated companion client

All multi-byte integer fields below are little endian unless explicitly part of the LPP encoding. `pk[32]` is the repeater's complete public key; values and hex examples exclude BLE link framing and encryption.

| Frame | Layout |
| --- | --- |
| Subscribe request | `32(hex) + pk[32] + 08 + push_tag[4] + duration_seconds[2] + reserved[1] + deltas_len[1] + LPP_min_deltas[deltas_len]` |
| Unsubscribe request | `32(hex) + pk[32] + 09` |
| Command queued | `06 + is_flood[1] + request_tag[4] + estimated_timeout_ms[4]` |
| Subscribe reply | `8C + 00 + request_tag[4] + accepted_seconds[2] + reserved[2] + scope_name` (and possible cipher padding) |
| Telemetry push | `8C + 00 + push_tag[4] + timestamp[4] + LPP_telemetry` (and possible cipher padding) |
| Unsubscribe reply | `8C + 00 + request_tag[4] + 8 zero bytes + 2 entropy bytes` (and possible cipher padding) |

`32(hex)` means command ID 50 decimal, not decimal 32. The repeater rejects an unacceptable subscription with an accepted duration of zero; a command queued response is not a successful subscription. Minimum-delta data is valid LPP records, 3–14 bytes total in the pinned server. Do not send malformed LPP. Example subscribe suffix (after the 32-byte key): `08 44 33 22 11 2C 01 00 04 01 74 00 0A`. This uses illustrative push tag `0x11223344`, duration 300 seconds, reserved zero, LPP channel 1, voltage type 116 (`0x74`), big-endian threshold 10 hundredths of a volt (0.10 V). Use a fresh distinct push tag for a real subscription. Wait for the solicited reply before another advanced request. Check accepted duration and returned scope; if zero, inspect repeater ACL/region/configuration rather than changing the companion. Choose a sensor/threshold with a realistic opportunity to change; do not assume a fixed reporting cadence. Unsubscribe after test and account for packets already in flight.

#### Delivery and limitations

The existing native engine uses full-key authorization for matching pending requests and accepts unsolicited authenticated known-contact responses into an eight-frame session-local best-effort data queue. The app receives the existing opaque 0x8C payload, which has no sender-key field. Use unique tags across subscriptions and outstanding requests; do not treat a tag alone as proof of the sender. Same-tag ambiguous responses and same-peer responses during pending login are intentionally suppressed by native safety rules. Padding is forwarded, not trimmed heuristically. Raw-log frames are evicted before semantic data pushes; congestion, insufficient MTU or a disconnected phone can lose updates. No offline retention or replay after reconnect; a repeater subscription may remain active until it expires or the client unsubscribes. No new RF traffic unless the client requests a subscription or the repeater subsequently transmits data; existing keepalives and RX remain unchanged. Actual power impact depends on traffic.

#### Verification

Historical Stage 10.6 verification covered selected native command/response handling (39,535 assertions). This does not verify physical BLE/RF or client/repeater interoperability. No host tests, runners or SDK stubs are retained or required.


Stage 10.7 documentation is user-published at `e98a667`, with no host test files. Physical Android/repeater interoperability remains unconfirmed. Stage 11 preserves protocol v14 and consolidates equivalent wire and dispatch helpers; native acceptance pending.

### Automatic repeater cleanup

Authenticated local CLI: `get repeater.retention`, `set repeater.retention off`, `set repeater.retention 7d`, `get repeater.cleanup.interval`, `set repeater.cleanup.interval 12h`. Both durations accept integer seconds or s/m/h/d suffixes. Retention 0 disables; cleanup interval must be 60..31536000 seconds. The owner persists via the normal SD settings batch. These commands are restricted over RF. Automatic contact removal uses the existing best-effort 0x8F full-key discovery push; a disconnected or congested client may need a full contact refresh. See [Repeater cleanup](RepeaterCleanup.md).

### Bluetooth self-telemetry and GNSS

The authenticated local command 39 (four bytes) returns self-telemetry with the existing 0x8B header and Cayenne LPP records, including actual eligible GNSS position when altitude is valid. Unlike RF telemetry or advert generation, this private BLE command does not require `share_position`, `gps_source` or remote telemetry permissions. It never uses manually configured advert coordinates as GPS data. The separate `CompanionPlatform::local_gps_position` callback is reserved for authenticated local Bluetooth self-info and self-telemetry. Remote telemetry uses the original permission, contact flag, request-mask, GPS-source and share-position checks, and ordinary adverts keep their own existing gates. APP_START and remote response wire formats are unchanged.

Authenticated APP_START (SELF_INFO) reports the configured position source independently of `share_position`. Manual source returns saved manual coordinates, or zeros if no manual position is configured. GPS source reads the eligible GNSS cache through `local_gps_position`, including a valid 2D fix because SELF_INFO contains no altitude. It never falls back to manual coordinates. If no eligible GPS position is available, both coordinates are zero in that response; saved On-demand mode can queue the same non-blocking refresh. Request APP_START again (for example by reconnecting) to obtain the newly available fix. The advert sharing flag and all RF/export permissions remain unchanged.

If the GPS cache is stale or unavailable in saved On-demand mode, the callback queues the existing coalesced position refresh and immediately returns no location in this response, retaining available battery/temperature. A later request can include the position if it has a fresh 3D/combined fix with valid altitude. The refresh does not block the mesh task, start an extra task, change sharing settings or transmit an additional BLE/RF response.
