# MeshCore application API — 4.7

Current milestone: **4.7 — Public application API**, implemented and target-accepted on the basis of the four incremental development builds. Outgoing smartphone synchronization (4.7.4) is deferred by user decision. The clean production overlay restores the ordinary WatchUI coordinator; its final ESP-IDF build and startup remain to be confirmed. See [production baseline](MeshCoreProductionBaseline.md) for recorded target evidence and remaining physical checks. No release authorized.

## Scope

WatchUI will show MeshCore status, read messages, select private contacts or channels and send UI-defined predefined messages. MeshCore does not store templates or implement a configuration UI. The smartphone remains the administration interface. Additional typed companion-equivalent operations can be exposed in later increments if required. There is no graphical UI yet; local text submission is now implemented. Existing radio, settings, contact/channel mutation, message-read and retention functions remain source-compatible; their semantics are unchanged.

## Read interface (implemented)

Include `MeshCoreApp.h`. Call after `meshcore::init()` in task context; not from ISR. All returned objects are independent caller-owned values. The combined status and recipient interface has two functions:

```cpp
void get_application_status(ApplicationStatus &out);
bool get_channel_recipient(size_t slot, uint32_t revision, ChannelRecipient &out);
```

`ApplicationStatus` contains:

| Field | Meaning |
|---|---|
| `mesh` | Worker readiness, owner counters, engine status/statistics |
| `radio` | Selected/applied configuration, actual availability, RSSI/SNR validity, traffic/counters and errors |
| `companion` | BLE activity, connection/authentication, readiness and transport statistics |
| `identity` | Public identity and validity, never private key |
| `storage` | Loaded state, dirty status, counts, contact/channel/settings revisions and errors |
| `inbox` | Current message/conversation/unread/unsynced counts, revision, eviction/expiry and latest inbox operation |
| `node_name`, `node_name_valid` | Current node name when the complete runtime is ready; otherwise empty/false |
| `channel_recipients_ready` | The current channel revision has a complete published opaque identity projection |
| `events` | State/data notification attempt revisions, last completed tracked command and per-kind event drops |

The getter uses one state-mutex acquisition. It copies already published subsystem samples, not hardware measurements at a single instant. Use `storage` and `inbox` as the authoritative collection counts and revisions rather than the separately sampled engine diagnostic counters. Worker `State::ready` does not imply a loaded dataset; `mesh.runtime_ready` indicates dataset startup completed. `radio.available` and `companion.ready` separately indicate operational state. Without SD or during fault/startup, unavailable fields remain invalid; caller output is overwritten with the current values, not retained stale UI data. Bluetooth is not required for status or recipient reads. Do not hold the state lock across rendering; callers cannot acquire it directly.

## Read-only recipient selection

Contacts already have a complete 32-byte public key in `ContactRecord`. Use `get_contact(index, status.storage.contact_revision, record)` within `storage.contact_count`. A contact index is revision-local. Local send commands validate the full key again in the owner. Never retain a pointer into native storage.

Channels occupy stable slots, potentially sparse. Read the ordinary `get_channel()` if only a name and used flag are needed. For message navigation and sending, use `get_channel_recipient()`. It returns `ChannelRecipient { used, name, conversation }`. `conversation.channel` is true on occupied slots; `conversation.key` is the same boot-local HMAC-derived identifier used by existing inbox channel records. The user of the getter supplies the slot and the current `storage.channel_revision`. The identifier follows the underlying group key: renaming or moving it preserves conversation identity, rekeying changes it, duplicate keys share the same identity. Never persist these identifiers across reboot. No PSK or derivation key is exposed.

A true return may describe an unused slot (`used=false`, empty name/identity). False leaves the caller's output unchanged: runtime unavailable, stale revision, incomplete projection, or out-of-range slot. Do not use the output after a false return. Iterate only the required part of the 40-slot range (`storage_config::max_channels`), not the occupied count as a slot bound. If a revision changes or projection is not ready, abandon the stale list and refresh at the next normal UI update; no tight retry loop.

Illustrative use (not a shipped application):

```cpp
meshcore::ApplicationStatus s{};
meshcore::get_application_status(s);
if (s.mesh.runtime_ready && s.channel_recipients_ready) {
    meshcore::ChannelRecipient recipient{};
    if (meshcore::get_channel_recipient(0, s.storage.channel_revision, recipient)
        && recipient.used) {
        // recipient.name and recipient.conversation are independent copies.
        meshcore::MessageInfo messages[2]{};
        size_t written=0;
        // Re-read the inbox revision if it has changed since s was captured.
        if (meshcore::get_messages(recipient.conversation, 0, messages, 2,
                                   s.inbox.revision, written)) {
            // Consume only written independent message copies.
        }
    }
}
```

## Message reading and sends

The existing `get_inbox_status`, `get_conversation`, `get_message` and `get_messages` APIs remain available, with up to 16 messages per page, revision checking and boot-local message IDs. Reading a copy does not mark a message read. `mark_message_read` and `mark_conversation_read` submit owner commands; watch read state and smartphone synchronization remain independent. Existing EventBus hints can be missed; refresh from current revisions. See [MeshCoreInbox](MeshCoreInbox.md) and [EVENTBUS](EVENTBUS.md).

4.7.2 implements bounded correlated command results, described below. 4.7.3 adds typed private and channel text sends and uses the existing delivery tracker, without going through the phone protocol. 4.7.4 outgoing smartphone history is deferred by user decision. The existing text sync selection and encoder reject outgoing records, and upstream v14 sync responses 7/8/16/17 represent received messages; `RESP_CODE_SENT` is a reply to the phone's own command. No compatible outgoing-history response is established. Do not disguise an outgoing private message as incoming from the recipient, or assume successful notification submission proves display or durable phone history. Preserve current incoming synchronization. See the application event contract below.

## Channel recipient projection and resources

The single owner uses the existing `NativeEngine::channel_id()` to calculate an opaque identity for each occupied channel. `ChannelIdentitySnapshot` is a derived projection of up to 40 identifiers, tagged by channel revision, within the PSRAM Runtime. No second mutable database, PSK cache, per-read HMAC, new I/O, persistent allocation outside Runtime or periodic wake. Refresh only on first usable activation or revision change. Prepare the projection outside the state mutex, then copy the entire result under it. A mismatch with the authoritative occupied count disables the projection for that revision and logs one real error. Empty tables are valid. Reads check the revision and use the existing bounded channel name getter. This adds 1328 bytes to the measured target Runtime. All native engine members and storage file formats are unchanged; engine source gains only an owner-only read helper. Existing `inbox_status()` shares the same locked copy helper as the new overview. No additional CMake source registration, SDK options or protocol changes.

## Correlated commands

The typed interface stays small. Existing untracked actions and companion wire commands continue to work without creating result records. Callers that need a correlated result can use the tracked overloads:

```cpp
using CommandId = uint64_t; // namespace meshcore
// Public declarations (see MeshCoreApp.h for the actual types).
esp_err_t mark_message_read(uint64_t message_id, CommandId &out_id);
esp_err_t mark_conversation_read(const ConversationId &conversation, CommandId &out_id);
esp_err_t reset_new_message_counter(CommandId &out_id);
bool get_command_result(CommandId id, CommandResult &out);
```

`ESP_OK` on submission means a copied owner command and its result reservation were accepted together. An invalid argument, unavailable state or full queue rejects the command and sets `out_id=0`; it consumes no ID, result slot or wake notification. IDs are nonzero, monotonic 64-bit values valid only within the current boot. They are distinct from message IDs. The getter is a task-safe value copy, not a blocking wait, and false leaves output unchanged. A missing result is unknown or evicted, never evidence of success.

`CommandResult` contains `id`, `state` (`pending`, `succeeded`, `failed`), `result` (meaningful only after terminal execution) and `message_id` (zero for inbox operations or failed sends; nonzero for successful local packet queuing in 4.7.3). The command may already be terminal on the first read. This is owner-command completion, not RF transmission, ACK or smartphone delivery. No cancellation API, retry, durable result store or automatic new task. A reset/reboot discards all IDs and results. Lifecycle preflight continues to reject outstanding queued work.

The 32-entry ledger is shared by pending and completed records and is kept in PSRAM Runtime. It reserves a slot and publishes the ID only after FIFO insertion succeeds. When full, a later accepted tracked command replaces the oldest completed record; pending entries are never evicted. Read/copy results promptly; there is no guarantee of retention after 32 or more subsequent tracked admissions. Untracked and BLE operations do not evict tracked records. The owner processes the same four-command budget and wakes Main on completion as before. 4.7.5 adds a completion hint; consumers can also query the result on their ordinary update pass; no busy wait.

Example:

```cpp
meshcore::CommandId id=0;
if (meshcore::mark_message_read(message_id,id)==ESP_OK) {
    // Remember id in the application until a later update.
}
// On a later UI update:
meshcore::CommandResult r{};
if (meshcore::get_command_result(id,r)) {
    if (r.state==meshcore::CommandState::succeeded) { /* read action executed */ }
    else if (r.state==meshcore::CommandState::failed) { /* inspect r.result */ }
}
```

The private `CommandResults.h` uses a fixed array and bounded scans, with no allocation or wait. All ledger methods use the existing state mutex. Actual dispatch returns its result directly; `process_next_command()` publishes the correlated result and increments processed count together. The old latest-operation revisions remain for existing callers. The measured 4.7.2 target Runtime increase is 904 B, including the result ledger and mailbox command IDs. No native engine changes, persistent formats, new production deadlines or protocol changes.

## Local text sends

```cpp
esp_err_t send_private_message(const uint8_t public_key[32], const char *text,
                               size_t length, CommandId &out_id);
esp_err_t send_channel_message(const ConversationId &channel, const char *text,
                               size_t length, CommandId &out_id);
```

Call in task context after init. Input arrays must be valid for the specified sizes during the call. Text length is byte count (excluding any terminator), 1..160 bytes, no embedded NUL. The API copies the bytes and appends its own terminator. The full public key and channel ID are copied, not borrowed. Zero or null key and wrong channel-ID kind fail synchronously. A valid request can still be rejected at admission (state, missing dataset, lifecycle freeze, full FIFO/result ledger); rejection returns a zero command ID. `ESP_OK` means accepted, not sent. Recipient and channel payload limits are checked at execution against the actual owner state. Radio availability, valid UTC, native tuning, packet capacity, and current recipient validity are prerequisites. Current node name plus `": "` counts toward the channel's 160-byte limit; reject oversized input instead of truncating. No automatic retry or template policy in MeshCore.

Local private addresses use all 32 key bytes, unlike the BLE prefix format. No self send, temporary anonymous-peer send or accidental ambiguous prefix routing. The channel API uses the boot-local opaque conversation ID from `get_channel_recipient`; resolve directly against native current channels at execution (not a stale UI slot or cached projection). An unchanged group key follows a rename or move; rekey/removal rejects the old identity unless another configured alias still represents that original key. First configured alias is canonical. Resolution hashes only occupied channels and occurs in the owner, outside the snapshot lock. The local send uses the pinned native unique-clock convention after recipient/capacity validation and with valid UTC, attempt zero, existing upstream packet generation and final native CAD. Flood uses the saved default scope; temporary phone override remains untouched. Phone prefix/slot send signatures, packet generation, timestamps, attempts and session scopes are preserved.

Example (caller owns UI templates and confirmation):

```cpp
constexpr char text[] = "Arrived safely";
meshcore::CommandId id=0;
if (meshcore::send_channel_message(recipient.conversation,text,sizeof(text)-1,id)==ESP_OK) {
    // remember id; don't block or retransmit automatically
}
// on a subsequent update:
meshcore::CommandResult r{};
if (meshcore::get_command_result(id,r) && r.state==meshcore::CommandState::succeeded) {
    meshcore::MessageInfo m{};
    if (meshcore::get_message(r.message_id,m)) {
        // display m.delivery; update using the existing inbox revision hint
    }
}
```

The shared 16-entry FIFO now holds a bounded text payload alongside existing command types. The existing state-lock admission and 32-slot result ledger return a correlated terminal owner result: nonzero `message_id` on successful native packet queuing, zero on failure. `pending` and `succeeded` describe owner execution only. The existing inbox holds the actual outgoing record, initialized read and `watch_originated=true`; it neither increases incoming unread/new counts nor emits a received-message notification. The same shared tracker progresses queued -> transmitted, acknowledged/timed_out for private sends, or failed. Local ACKs do not occupy the phone confirmation FIFO. Existing phone transmissions retain generation-bound confirmations. The origin flag participates in logical equivalence but is not a new disk/wire field. Outgoing `companion_synced=true` retains the historical receive-only sync exclusion/expiry behavior; it does not prove phone history. Outgoing synchronization is deferred (4.7.4). The APIs require no BLE connection or enabled BLE stack.

No new permanent task, new queue, change to persistent storage or protocol v14. The measured 4.7.3 target Runtime increase is 3208 B, including 8 B in the native engine. The final clean production heap measurements remain pending.

## 4.7.4 deferred — outgoing smartphone history

The standard pinned companion protocol v14 supports received-message sync, not local outgoing history. Existing responses 7/8/16/17 represent received messages; response 6 and push 0x82 are tied to the phone's sends. There is no documented outgoing record carrying direction, destination, text and delivery. User decision: skip this increment. Preserve `watch_originated` records in volatile inbox, keep incoming sync unchanged, no invented receive direction, unsolicited send result, custom wire extension or RF replay. Revisit after compatible upstream/client support and agreement. See [MeshCoreSync](MeshCoreSync.md).

## Application events

Use the existing typed EventBus in Main. `events::MeshCoreStateChanged{revision}` and `events::MeshCoreDataChanged{revision}` are coalesced hints. `events::MeshCoreCommandCompleted{command_id}` is attempted once for each recorded tracked terminal result, including failure. `ApplicationStatus.events` (`ApplicationEventStatus`) contains `state_revision`, `data_revision`, `last_completed_command`, `state_event_drops`, `data_event_drops` and `command_event_drops`. No additional public getter or submission API is needed. Event payload types are in Core `events/MeshCoreEvents.h` without layer dependencies.

The state signature includes readiness, identity validity, engine availability/errors, storage availability/errors/dirty state, radio availability/configuration/errors/operation revision, BLE connection/authentication/session/operation status and channel recipient projection availability. Transient TX/RX toggles, signal/packet counters and stack measurements are not notification triggers. Storage contact/channel/settings revisions are compared separately; multiple mutations in a publication pass coalesce. Startup transitions (including allocation/identity failure), final owner-pass samples and SD batch outcomes are covered. The new data/state revision values advance before publication and are boot-local attempt markers (compare for inequality, like collection revisions); they do not imply an instantaneous snapshot of every subsystem or that the event was delivered. Data reads must still check individual storage revisions, and channel access requires current complete recipient projection. A snapshot can reflect a changed field before its next notification pass. The bounded result ledger and latest completed ID update together before the completion event, outside the queue lock; terminal results may expire before a delayed consumer reads them. No confirmation of RF transmission is implied by a completion event.

Consumer contract: subscribe in Main outside callbacks, set dirty flags in callbacks, refresh from `get_application_status()` on activation/resume, hints and ordinary refresh passes, compare current storage/inbox revisions, and retrieve each outstanding command result. Never treat a missing/expired result as evidence of failure or blindly retry. On overflow, the new per-kind drop counters and existing inbox drop counters reveal failed attempts; no automatic event replay. No new task, mailbox, EventBus capacity, production timer or periodic wake. `MessageReceived` and `MessageInboxChanged` retain their existing behavior. A later dedicated WatchUI task must not register subscriptions itself or render inside Main callbacks; Main owns the registry and can relay dirty state using the future UI handoff contract. See [EVENTBUS](EVENTBUS.md).
