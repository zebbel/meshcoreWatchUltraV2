# Messaging, inbox and synchronization

[MeshCore](README.md) · [Application API](ApplicationAPI.md) · [Types](Types.md)

Local application and authenticated phone sends execute through the same owner and native packet builders. Full 32-byte private peer key for local UI, unique prefix resolution for phone. Channel application sends use boot-local opaque identity following original group key, not slot/name. Text length 1–160 bytes, valid UTF-8 with no embedded NUL; channel sender prefix counts toward limit. Invalid UTF-8/control bytes are rejected by the MeshCore owner (a local mailbox acceptance alone does not mean validation or RF queueing succeeded). Valid clock and native packet capacity required. Outgoing watch messages use saved default flood scope, not temporary phone scope. No invented received frame or automatic retry.

```mermaid
stateDiagram-v2
    [*] --> Queued: native packet queued
    Queued --> Transmitted: RF terminal success
    Queued --> Failed: RF failure
    Transmitted --> Acknowledged: matching private ACK
    Transmitted --> TimedOut: private ACK deadline
```

Conceptual outgoing path; received is a separate kind of record. A channel message is not assigned a fabricated private ACK. CommandResult succeeded indicates queued; use MessageInfo.delivery for actual state. Late/duplicate/conflicting ACK cannot complete unrelated record. Upstream MeshCore v1.19.0 checks the original ACK route before marking the packet non-retransmittable; the native owner retains its existing ACK tracker and delegates the return-path retry to upstream.

## Text validation (Stage 10.2)

Before the upstream receive callback, the native owner validates bounded UTF-8 scalar sequences, message-specific metadata length, text length and zero padding. TAB, LF and CR are allowed; overlong encodings, surrogates, out-of-range code points and incomplete sequences are rejected. Private text accepts the upstream optional extended attempt byte (4–254) directly after the first NUL; channel text accepts only zero padding. A plaintext that ends exactly at the block boundary needs no in-band terminator. Existing zeroed tail storage protects upstream termination and attempt-byte reads. Outgoing text must pass the same scalar validation; private attempt 255 is rejected because v1.19.0 treats it as invalid padding. The ordinary 160-byte limit and channel prefix budget are unchanged.

CLI_DATA (type 1) receive/sync accepts up to 163 bytes, accommodating the upstream 160-byte reply plus a three-byte reflected prefix. CLI_COMMAND (type 3) and outgoing sendCommandData retain the 160-byte limit. Native remote reply formatting is limited to 161 bytes including NUL, or 164 when the prefix is reflected; the upstream 169-byte workspace includes its five metadata bytes. The CLI ring remains 32 entries, boot-local. No new commands, permissions, persistence or v14 frame layout changes. A full reflected reply fits a 179-byte v14 sync frame; existing MTU checks still apply.

## Inbox

1000 text records in PSRAM, no persistent history. Message IDs and channel conversation IDs boot-local. Newest insertion order, revision-based pagination (16/page). Default retention 86400 s, supported 1..31536000; eligible synchronized records expire by monotonic deadline. Unsynchronized incoming protected from age expiry, not capacity eviction. Oldest evicted on capacity; count losses. Read flags, new-message counter and companion synchronization are independent. Watch-originated outgoing records start read and excluded from receive-only sync, not proof of phone history delivery. Binary and CLI repositories separate.

## Smartphone synchronization

Protocol v14 incoming receive-only sync selects oldest eligible record, binds stable ID to exact session and advances only on same-session host submission outcome. Host submission is not phone persistence. No fake outgoing-history extension; outgoing phone/watch history synchronization remains deferred. Session change or failure abandons unsafe transfer. Use authoritative copies when EventBus hints missed.

Detailed references: [native messaging](../MeshCoreMessaging.md), [inbox](../MeshCoreInbox.md), [synchronization](../MeshCoreSync.md), [application contract](../MeshCoreApplicationAPI.md). Physical RF interoperability remains limited to recorded evidence. See [Stage 10 handover](https://github.com/zebbel/meshcoreWatchUltraV2/blob/78129ddf770861697f8d8234c309270e7ace37af/MESHCORE_V1_19_UPDATE_HANDOVER.md) for Stage 10.2 host checks and target acceptance status.
