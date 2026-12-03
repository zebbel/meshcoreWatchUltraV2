# Smartphone synchronization

Command 10 selects oldest eligible incoming text, binary or CLI record in owner insertion order. Separate repositories use stable boot-local ID namespaces and chronology anchors, including when timestamps tie. Resolve private/CLI peer by unique current six-byte prefix for full-key record, channel by original opaque identity and current configured slot. Unknown/deleted/replaced mappings are ineligible but retained until eligible or evicted. Do not copy secret channel keys into records or public data.

| Response | Layout after code |
|---|---|
| 7 private, app target <3 | peer prefix6, path len, text type, sender time LE32, optional signed prefix4, text |
| 16 private, target >=3 | SNR Q4 i8, two reserved zero bytes, same remaining fields as 7 |
| 8 channel, target <3 | slot, path len, text type 0, sender time LE32, exact sender:text |
| 17 channel, target >=3 | SNR Q4 i8, two reserved zeros, same remaining fields as 8 |
| 27 binary | SNR Q4, zero, zero, slot, path len, type LE16, length, exact data |
| 10 | no more eligible records; no payload |

CLI_DATA/CLI_COMMAND use private response layout with types 1/3 and their native text; no synthetic signed prefix. Path 0xff indicates direct/unknown as defined by native frame. No truncation for insufficient MTU. `0x83` waiting indication is best effort; combined arrival sequence rearms latch, not a counted message queue. `APP_START` and session invalidation reset appropriate transfer state.

Only successful same-session Bluetooth host submission completes selected stable ID. A failed queue/submission, timeout or disconnected session does not mark/remove it. An evicted ID cannot complete a reused slot. Text marks companion_synced and remains until retention/eviction; binary/CLI are removed on completion. Watch read and new count stay independent. No guarantee of app-level exactly-once receipt on arbitrary interrupted transfer, because protocol has no app persistence acknowledgement. Previous user confirmed three messages appeared once through connected/offline/reconnect flow; see [MeshCoreProductionBaseline](MeshCoreProductionBaseline.md) for precise evidence. No synthetic messages in production.

## Watch-originated outgoing records (4.7.3 boundary)

The shared inbox records `watch_originated=true` for public-API local sends and tracks their native transmission and private ACKs. They do not generate companion send-confirmation frames, because no phone SEND command initiated them. The existing incoming sync selector and encoder continue to reject all outgoing records. `companion_synced=true` on outgoing records is the legacy exclusion/retention convention, not proof that the phone has received the message. 4.7.4 was explicitly deferred by the user after compatibility investigation. Watch-originated messages remain only in the watch inbox; no new wire frames or replay. The pinned v14 receive frames contain no documented outgoing direction or destination-aware outgoing-history representation. Do not send a fake incoming DM or unsolicited command result. Preserve all existing incoming-sync behavior. Revisit outgoing history only when a compatible mechanism is agreed.
