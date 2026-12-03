# Messaging, inbox and synchronization

[MeshCore](README.md) · [Application API](ApplicationAPI.md) · [Types](Types.md)

Local application and authenticated phone sends execute through the same owner and native packet builders. Full 32-byte private peer key for local UI, unique prefix resolution for phone. Channel application sends use boot-local opaque identity following original group key, not slot/name. Text length 1–160 bytes, no embedded NUL; channel sender prefix counts toward limit. Valid clock and native packet capacity required. Outgoing watch messages use saved default flood scope, not temporary phone scope. No invented received frame or automatic retry.

```mermaid
stateDiagram-v2
    [*] --> Queued: native packet queued
    Queued --> Transmitted: RF terminal success
    Queued --> Failed: RF failure
    Transmitted --> Acknowledged: matching private ACK
    Transmitted --> TimedOut: private ACK deadline
```

Conceptual outgoing path; received is a separate kind of record. A channel message is not assigned a fabricated private ACK. CommandResult succeeded indicates queued; use MessageInfo.delivery for actual state. Late/duplicate/conflicting ACK cannot complete unrelated record.

## Inbox

1000 text records in PSRAM, no persistent history. Message IDs and channel conversation IDs boot-local. Newest insertion order, revision-based pagination (16/page). Default retention 86400 s, supported 1..31536000; eligible synchronized records expire by monotonic deadline. Unsynchronized incoming protected from age expiry, not capacity eviction. Oldest evicted on capacity; count losses. Read flags, new-message counter and companion synchronization are independent. Watch-originated outgoing records start read and excluded from receive-only sync, not proof of phone history delivery. Binary and CLI repositories separate.

## Smartphone synchronization

Protocol v14 incoming receive-only sync selects oldest eligible record, binds stable ID to exact session and advances only on same-session host submission outcome. Host submission is not phone persistence. No fake outgoing-history extension; outgoing phone/watch history synchronization remains deferred. Session change or failure abandons unsafe transfer. Use authoritative copies when EventBus hints missed.

Detailed references: [native messaging](../MeshCoreMessaging.md), [inbox](../MeshCoreInbox.md), [synchronization](../MeshCoreSync.md), [application contract](../MeshCoreApplicationAPI.md). Physical RF interoperability remains limited to previously recorded evidence; no new tests added.
