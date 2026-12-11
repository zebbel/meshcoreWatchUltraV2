# MeshCore application API

[MeshCore](README.md) · [Header: MeshCoreApp.h](../../meshcore/meshcore/include/MeshCoreApp.h) · [Types](Types.md) · [Application developer guide](../watch_ui/ApplicationDevelopment.md)

Namespace `meshcore`. Use these functions from task context after foundation init. The owner performs protocol/I/O. Getters return bounded independent copies; do not retain internal references. Mutation calls queue commands; `ESP_OK` means accepted only. State/revision/ledger getters establish terminal execution, and inbox delivery separately establishes RF progress. State ready is different from loaded dataset and subsystem availability. No phone connection is needed for local text sending.

## Status and read APIs

| Signature | Contract / calling context |
| --- | --- |
| `void get_application_status(ApplicationStatus &out)` | One bounded copy of identity, storage, radio, companion, inbox and published engine status; no I/O/crypto. Works during startup/fault. |
| `Status get_status()` | Task-safe owner status. |
| `bool is_ready()` | Dataset loaded and startup attempts completed; not proof RF or BLE operational. |
| `RadioStatus get_radio_status()` | Latest published radio state/result. |
| `bool get_radio_config(RadioConfig &config)` | False if no profile applied to hardware. |
| `CompanionStatus get_companion_status()` | Latest published companion state/result. |
| `IdentityInfo get_identity()` | Sanitized public identity, no private key. |
| `StorageStatus get_storage_status()` | Storage state, revisions, dirty/result status. |
| `bool get_settings(NodeSettings &settings)` | Value copy if loaded. |
| `bool get_contact(size_t index, uint32_t revision, ContactRecord &contact)` | Dense contact index at matching contact_revision; false on invalid/stale. |
| `bool get_channel(size_t index, uint32_t revision, ChannelInfo &channel)` | Stable slot, matching channel_revision; sanitized (no secret). |
| `bool get_channel_recipient(size_t slot, uint32_t revision, ChannelRecipient &out)` | Read opaque channel ID for actual original key. True includes unused slot; false leaves output unchanged. |

Use `storage_config::max_contacts` (currently 510) and 40 stable slots, not occupied channel count as maximum slot index. Get the revision from StorageStatus; abandon a stale list and refresh at the next normal tick. Channel recipient identity follows unchanged key, not name or slot; rekey/removal can invalidate recipient. Opaque IDs are boot-local.

## Radio and administration commands

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t configure_radio(const RadioConfig &config)` | Queue requested validated profile. Check RadioStatus.operation_revision/result after execution. |
| `esp_err_t start_radio()` | Queue radio start. |
| `esp_err_t stop_radio()` | Queue stop. |
| `esp_err_t restart_radio()` | Queue restart. |
| `esp_err_t send_advertisement(bool flood = false)` | Queue explicit advert; inspect advert_operation_revision/result and engine counters. |
| `esp_err_t start_companion()` | Queue start; inspect CompanionStatus operation status. |
| `esp_err_t stop_companion()` | Queue stop. |
| `esp_err_t reload_storage()` | Retry initial load only; no hot replacement. |
| `esp_err_t set_settings(const NodeSettings &settings)` | Queue validated settings; persistence is a later dirty save. |
| `esp_err_t set_repeater_retention(uint32_t seconds)` | Queue repeater retention (0 disables; 1..31536000 s). |
| `esp_err_t set_repeater_cleanup_interval(uint32_t seconds)` | Queue cleanup interval (60..31536000 s; default 43200). |
| `esp_err_t upsert_contact(const ContactRecord &contact)` | Queue insert/update using full public key. |
| `esp_err_t delete_contact(const uint8_t public_key[32])` | Queue delete by full key. |
| `esp_err_t set_channel(size_t index, const ChannelConfig &channel)` | Queue slot update including supplied secret; never log secret. |
| `esp_err_t delete_channel(size_t index)` | Queue delete stable slot. |

Smartphone remains the intended advanced administration interface; preserve authorized settings, regulatory profile and data. A later write error is not implied by queue acceptance. Data operations expose latest executed operation/revision, not the tracked command ledger. See [Storage](Storage.md).

## Inbox and conversation reads

| Signature | Contract / calling context |
| --- | --- |
| `MessageInboxStatus get_inbox_status()` | Boot-local readiness, counts, revision, eviction/expiry/drops and latest operation. |
| `bool get_conversation(size_t index, uint32_t revision, ConversationInfo &out)` | Get current conversation at inbox revision; newest insertion first. |
| `bool get_message(uint64_t message_id, MessageInfo &out)` | Lookup stable boot-local message ID. |
| `bool get_messages(const ConversationId &conversation, uint64_t before_id, MessageInfo *out, size_t capacity, uint32_t revision, size_t &written)` | Bounded newest-first page (max 16); before_id=0 first page; false on stale revision; true empty page written=0. |

`message_page_capacity=16`. Use caller-owned output buffers. Do not allocate a huge local array on the 16 KiB UI stack without considering footprint. New revision invalidates paging; restart from a fresh snapshot. Message history is RAM-only. Read state, new-message counter and companion sync are independent.

## Correlated commands and local sends

| Signature | Contract / calling context |
| --- | --- |
| `bool get_command_result(CommandId id, CommandResult &out)` | Boot-local nonzero ID; false unknown/expired leaves out unchanged. 32 entries; pending never evicted. |
| `esp_err_t send_private_message(const uint8_t public_key[32], const char *text, size_t length, CommandId &out_id)` | Copy full key and 1..160 text bytes; no embedded NUL. On successful execution result.message_id identifies queued RF record. |
| `esp_err_t send_channel_message(const ConversationId &channel, const char *text, size_t length, CommandId &out_id)` | Copy opaque current channel identity and text. Channel limit includes node-name prefix. Owner revalidates original key. |
| `esp_err_t mark_message_read(uint64_t message_id, CommandId &out_id)` | Tracked read change, not companion sync. |
| `esp_err_t mark_conversation_read(const ConversationId &conversation, CommandId &out_id)` | Tracked conversation read change. |
| `esp_err_t reset_new_message_counter(CommandId &out_id)` | Tracked new-message notification counter reset. |

`CommandId=uint64_t`, zero never issued; `command_result_capacity=32`. Rejection returns zero ID. Valid clock, native packet capacity, radio and current recipient state required for execution. No automatic retry. Terminal succeeded means native packet queued, not transmitted or acknowledged. Query message delivery through the inbox. `CommandState` pending/succeeded/failed; `CommandResult.result` meaningful only terminal. Unknown result is not proof of failure; never blindly resend. See [Messaging](Messaging.md).

## Legacy untracked inbox operations

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t mark_message_read(uint64_t message_id)` | Queue read change; inspect inbox operation revision/result. |
| `esp_err_t mark_conversation_read(const ConversationId &conversation)` | Queue read change for conversation. |
| `esp_err_t reset_new_message_counter()` | Queue reset counter only; read state unchanged. |
| `esp_err_t set_message_retention(uint32_t seconds)` | Queue retention setting (1..31536000 s), persisted through settings path. |

## Foundation-only operations

| Signature | Contract / calling context |
| --- | --- |
| `void init(const CompanionPlatform &platform = {})` | Main-only worker creation; no wait for Startup-bound worker. |
| `esp_err_t configure_companion_platform(const CompanionPlatform &platform)` | Services binds callbacks before Startup release. |
| `void notify_companion_platform()` | Task-context Main-side platform completion wake. |
| `void loop()` | Layer interface; currently no protocol work. |

`CompanionPlatform` is the lower-layer callback contract, not the watch application interface: read_utc, request_time, time_result, battery_mv, position, temperature_c and request_shutdown (see exact [header](../../meshcore/MeshCoreCompanion/include/CompanionPlatform.h)). Callbacks do not synchronously re-enter owner. Position selection uses current settings and eligible cache only.

## Example: current recipient lookup

```cpp
meshcore::ApplicationStatus s{};
meshcore::get_application_status(s);
meshcore::ContactRecord contact{};
if (s.storage.loaded && s.storage.contact_count > 0 &&
    meshcore::get_contact(0, s.storage.contact_revision, contact)) {
    // Use contact.name and full contact.public_key for selection.
}
```

For actual local sends and confirmation examples see [Application development](../watch_ui/ApplicationDevelopment.md). EventBus hints are dispatched in Main and may drop; query current state on activation/resume and ordinary updates. No subscription changes or LVGL from Main callbacks. [Original detailed application contract](../MeshCoreApplicationAPI.md).

For automatic repeater cleanup, read both fields with `get_settings(NodeSettings &)`. Field-specific setters merge with current owner settings and report queue acceptance, not completed execution or SD persistence. Check `StorageStatus.operation_revision`, `last_operation`, `operation_result`, `settings_revision` and `dirty_files`. See [Repeater cleanup](RepeaterCleanup.md) for UI examples and timing rules.
