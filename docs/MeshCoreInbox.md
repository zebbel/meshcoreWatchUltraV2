# Volatile text inbox and conversations

`MessageInbox` is owner-owned inside PSRAM, fixed 1000 records. `MessageInfo` in `MeshCoreMessage.h` is the public value copy: boot-local ID, kind (direct/signed_direct/channel), delivery, independent outgoing/watch_read/companion_synced flags, conversation identity/name, sender fields, text up to 160 bytes plus terminator, sender timestamp, local UTC/monotonic time, encoded path and signal. Channel text keeps exact upstream `sender: text`; no fabricated fields. Plain and signed private messages share full peer-key conversation. Channel identity is keyed HMAC of the PSK with domain `MeshCore channel conversation v1`, opaque and boot-stable, not slot index. Renamed or moved channel keeps identity, replaced key does not.

Oldest record evicted on capacity even if unsynchronized; count evictions and unsynchronized loss. Default retention 86400 s, supported preference 1..31536000 s. Expire eligible synchronized records by monotonic deadline; unsynchronized incoming records are protected from age expiry, not capacity eviction. Outgoing records start read/synchronized. All records disappear at reboot; no SD history. Reading and companion synchronization never imply each other. New-message notification counter resets separately from unread state. No duplicate record for upstream duplicate packet handling.

## Application API

Read `MessageInboxStatus` (readiness/revision/count/capacity/conversations/unread/unsynced/new/evictions/expiry/deadline/drops/operation status). Public message lookup by ID, conversation metadata by revision, bounded message pages (max 16), all independent value copies. IDs never reused within boot; revision invalidation prevents mixed pages. Owner commands mark single message/conversation read, reset new counter and set retention. Queue acceptance is not execution. See actual `MeshCoreApp.h` signatures. Public API correlation/coherent multi-snapshot design is next milestone 4.7.

## Notifications

Stage up to 16 received IDs, publish outside state lock; coalesce changed revision per owner pass. `MessageReceived` contains ID, `MessageInboxChanged` revision. Drop counters distinguish missed notifications, not message loss. Read authoritative inbox after dropped or coalesced events. Event handlers must not own a duplicate message database or retain internal references. See [MeshCoreSync](MeshCoreSync.md), [EVENTBUS](EVENTBUS.md).
