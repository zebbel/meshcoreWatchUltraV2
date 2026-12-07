# Bluetooth — native NimBLE transport and bonds

[Hardware reference](README.md) · [Task ownership](../TASKS.md) · [Source component](../../hardware/Bluetooth/) · [Public header](../../hardware/Bluetooth/include/Bluetooth.h)

Owns native NimBLE lifecycle, GAP/GATT, security, service registration and bounded transport queues; does not execute the MeshCore companion protocol.

**Namespace:** `hardware::bluetooth` · **Include:** `#include "Bluetooth.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Hardware Bluetooth host plus task-context named consumers; MeshCore owns companion protocol |
| Link | One BLE link; up to two named services |
| Host task | nimble_host, 6144 B, configMAX_PRIORITIES-4, unpinned; while active |
| Controller | SDK controller task configured on CPU0 |
| Queues | 12 RX and 12 TX per transport, max 258-byte payload |
| Pairing | Fixed 100000–999999 or 0 for automatic six-digit PIN |

## Dependencies and control flow

```mermaid
flowchart TD
M["MeshCore companion"] --> Q["Transport RX/TX queues"]
Q --> H["nimble_host"]
H --> C["SDK controller"]
C --> P["Phone"]
H -->|Wake callback| M
H --> S["Cached coherent link snapshot"]
S --> M
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t configure(const Config &config)` | Task context while off; shared copied configuration, retained across restarts. |
| `esp_err_t request(const char *consumer)` | Named owner requests BLE; first starts stack. |
| `esp_err_t release(const char *consumer)` | Release owner; last performs host/controller cleanup; check actual error. |
| `Status get_status()` | Cached GAP state; includes sensitive pairing PIN, never log it. |

## Public types and constants

`max_consumers=2`, `max_name_length=31`. `State : uint8_t`: off, starting, idle, advertising, connected, authenticated, stopping, fault.

| Field(s) | Meaning |
| --- | --- |
| `Config.device_name` | const char* copied shared device name; existing hardware limit 29 bytes for legacy 31-byte scan response. |
| `Config.pairing_pin` | uint32_t 0=random six-digit PIN, otherwise 100000..999999. |
| `Status.state, mtu` | Lifecycle and negotiated MTU (default 23). |
| `Status.active_pairing_pin` | Sensitive current passkey; do not log. |
| `Status.connection_generation` | Link generation. |
| `Status.active_consumers` | Named owner count. |
| `Status.encrypted, authenticated` | Security flags. |

## Operation, errors and power behavior

Register services before startup while off. RX uses GATT write with response, TX notifications; companion readiness requires encrypted/authenticated/bonded/subscribed session. Link/transport generation invalidation clears old queues; no replay into new session. Queue acceptance differs from stack submission and phone receipt. Bounded host retry (8 attempts / 30 ms fallback); check errors and counters. Last release tears down host/stack; preserve bond ownership and do not delete arbitrary SDK records. Active PIN is sensitive. Application should not start a second NimBLE instance or directly inject MeshCore wire frames.

The production power policy retains the Stage 9.3.1 accepted connection interval request. For an encrypted/authenticated/bonded connection with an active subscribed service and a valid current descriptor, request 60–90 ms only if the current interval is shorter than 60 ms, peripheral latency is zero and the existing supervision timeout remains valid at the new maximum. Preserve latency and timeout. Reserve one attempt per connection before calling NimBLE outside the data mutex. No retry loop, forced disconnect on immediate refusal or override of later phone-requested timing; NimBLE may disconnect on a procedure timeout. Reconnect starts a fresh attempt. The phone negotiated 90 ms in native tests. Advertising remains 100–150 ms for the first 30 s, then 250–350 ms indefinitely. Stage 9.6 removes the timing diagnostic snapshot and A/B selector, not this negotiation policy or existing transport status, counters, bonds or security. See [historical measurements](PowerDiagnostics.md).

## Saved companion advertising name (Stage 10.5)

MeshCore supplies the saved override from its boot-latched device preferences to the existing configure/register path. Empty override retains the original identity-derived `MeshCore Watch-<suffix>` name. Authenticated local CLI name changes persist but do not modify active GAP, trigger a disconnect or reboot automatically. The configured effective name is shown by `get ble.name` even before the next reboot. New names are valid UTF-8 within 29 bytes; no truncation. The hardware BLE component, own-address configuration, consumer/UUIDs, bond ownership, security, PIN and timing remain unchanged. Actual smartphone discovery/cache behavior and existing-bond reconnect require watch acceptance. See [companion](../meshcore/Companion.md) and [storage](../meshcore/Storage.md).

## Usage

```cpp
auto companion = meshcore::get_companion_status();
// Use companion status for UI; keep pairing values out of logs.
```


## Transport API — BluetoothTransport.h

[Header](../../hardware/Bluetooth/include/BluetoothTransport.h)

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t register_transport(const TransportConfig &config)` | Register named UUID service and static-lifetime wake callback while off. |
| `esp_err_t unregister_transport(const char *consumer)` | Off only. |
| `TransportStatus get_transport_status(const char *consumer)` | Cached queue/session data. |
| `LinkSnapshot get_link_snapshot(const char *consumer)` | Coherent GAP and transport generations under one lock; no credential data. |
| `bool receive(const char *consumer, Frame &frame)` | Try dequeue; false when unavailable. |
| `bool receive_for_session(const char *consumer, uint32_t generation, Frame &frame)` | Atomic generation-bound authenticated/subscribed receive. |
| `esp_err_t send_for_session(const char *consumer, uint32_t generation, const uint8_t *data, size_t length)` | Atomic session-bound send queue acceptance. |
| `bool can_send(const char *consumer, size_t length)` | Capacity check, not reservation. |
| `esp_err_t send(const char *consumer, const uint8_t *data, size_t length)` | Nonblocking queue acceptance; no silent overwrite or delivery guarantee. |

`max_frame_size=258`; `queue_capacity=12`; `Wake=void (*)()` (nonblocking, may run host/caller task, only notify consumer; no Bluetooth API calls).

| Field(s) | Meaning |
| --- | --- |
| `Uuids.service[16], rx[16], tx[16]` | BLE little-endian UUID bytes. |
| `Frame.length, data[max_frame_size]` | uint16_t length and uint8_t payload. |
| `TransportConfig.consumer, uuids, wake` | Named service, UUIDs, optional static-lifetime callback. |
| `TransportStatus.registered, active, ready` | Registration, owner activation and session readiness. |
| `TransportStatus.session_generation, mtu` | Generation for invalidation and negotiated MTU. |
| `TransportStatus.rx_pending, tx_pending` | Queue occupancies. |
| `TransportStatus.tx_failed, tx_submitted` | Accepted frames discarded vs submitted to stack (not phone ACK). |
| `LinkSnapshot.state, connection_generation, encrypted, authenticated, transport` | Coherent link and transport snapshot; excludes PIN/credentials. |

## Bond API — BluetoothBonds.h

[Header](../../hardware/Bluetooth/include/BluetoothBonds.h)

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t remember_exclusive_bond(const char *consumer, uint32_t generation)` | Owner only; record exact authenticated peer of sole registered service; no-op if already recorded. |
| `esp_err_t verify_exclusive_bonds(const char *consumer)` | Active exclusive authenticated session; prove all security records classified before reset intent. |
| `esp_err_t forget_exclusive_bonds(const char *consumer)` | Boot only, controller off/no registered services; delete only recorded peers using peer-specific SDK API. |

[BondLedger.h](../../hardware/Bluetooth/include/BondLedger.h) is an implementation-support header, not a UI API. `BondPeer` stores identity address type and six bytes (no credentials); `bond_capacity=32`; `BondLedger.count/peers`, `contains/add` track unique valid peers. `valid_bond_peer`, `same_bond_peer`, `encode_bond_ledger`, `decode_bond_ledger` implement validation, equality and versioned 226-byte representation (`bond_ledger_size`). `shared_scope="*shared*"`, `exclusive_scope` and `next_scope` preserve exclusive or permanently shared ownership. Unknown/shared bonds refuse destructive recovery. See [Reset lifecycle](../MeshCoreResetLifecycle.md).
Historical design and validation: [Bluetooth.md](../Bluetooth.md).
