# MeshCore public value types

[Manual home](../README.md) · [Section index](README.md)

[MeshCore API](ApplicationAPI.md) · [MeshCoreApp.h](../../meshcore/meshcore/include/MeshCoreApp.h)

These are public value copies, not owner runtime pointers or wire/disk formats. Unless specified, counters are boot-local. Read validity and revision fields before consuming. Refer to the exact declaration links for C++ widths/defaults; only configuration inputs should be changed by callers.

## Application overview

`State : uint8_t`: off, waiting_for_startup, initializing, ready, fault.

| Field(s) | Meaning |
| --- | --- |
| `Status.state, last_error` | Owner infrastructure state and error. |
| `Status.commands_pending, commands_accepted, commands_processed, commands_rejected` | Queue occupancy and counters. |
| `Status.stack_high_watermark_bytes, runtime_psram_bytes` | Owner memory diagnostics. |
| `Status.ready_event_queued, runtime_ready` | Readiness hint admission and dataset/startup readiness. |
| `Status.engine` | EngineStatus. |
| `Status.advert_operation_revision, advert_operation_result` | Latest executed advert request outcome. |
| `ApplicationEventStatus.state_revision, data_revision` | Latest coalesced event attempt revisions. |
| `ApplicationEventStatus.last_completed_command` | Latest recorded tracked command ID. |
| `ApplicationEventStatus.state_event_drops, data_event_drops, command_event_drops` | Rejected event counters. |
| `ApplicationStatus.mesh, radio, companion, identity, storage, inbox` | Published subsystem snapshots; ages may differ. |
| `ApplicationStatus.node_name[32], node_name_valid, channel_recipients_ready, events` | Name, validity, projection readiness, event stats. |
| `ChannelRecipient.used, name[32], conversation` | Stable slot occupancy/name and boot-local opaque original channel key ID. |
| `CommandResult.id, state, result, message_id` | Nonzero boot ID, pending/succeeded/failed, terminal error, successfully queued local message ID. |

`CommandId=uint64_t`; `CommandState : uint8_t` pending, succeeded, failed. `message_page_capacity=16`, `command_result_capacity=32`.

## Radio — [RadioConfig.h](../../meshcore/MeshCorePort/include/RadioConfig.h)

`RadioState`: off, receiving, transmitting, fault. `RadioOperation`: none, configure, start, stop, restart. `TxResult`: none, pending, success, failed, timeout, aborted (all enum classes uint8_t).

| Field(s) | Meaning |
| --- | --- |
| `RadioConfig.frequency_hz` | uint32_t Hz; default 0 means no selection. |
| `RadioConfig.bandwidth_hz` | uint32_t Hz, default 62500. |
| `RadioConfig.spreading_factor, coding_rate` | uint8_t default 8 / 8 (CR denominator 5..8). |
| `RadioConfig.tx_power_dbm` | int8_t default 10 dBm. |
| `RadioStatus.state, available, profile_selected, configured` | Lifecycle/actual availability and profile flags. |
| `RadioStatus.selected, applied, preamble_symbols` | Requested vs applied configuration; native SF-derived preamble (32 SF7/8, 16 SF9–12). |
| `RadioStatus.signal_valid, last_rssi_dbm, last_snr_db` | Last measured packet signal validity and dBm/dB. |
| `RadioStatus.packets_received, packets_transmitted, rx_airtime_ms, tx_airtime_ms` | Packet counters and calculated completed-packet airtime, not measured occupancy. |
| `RadioStatus.receive_errors, transmit_errors, transmit_timeouts, transmit_aborted` | RF errors/outcomes. |
| `RadioStatus.cad_scans, cad_busy, cad_errors` | Channel activity counters. |
| `RadioStatus.last_tx_result, last_error, cleanup_error` | Actual result and cleanup errors. |
| `RadioStatus.operation_revision, last_operation, operation_result` | Last executed lifecycle command. |

## Dataset — [MeshCoreData.h](../../meshcore/MeshCoreStorage/include/MeshCoreData.h)

`storage_config::max_contacts=510`, `max_channels=40`, `write_interval_seconds=600` ([config](../../meshcore/MeshCoreStorage/include/MeshCoreStorageConfig.h)). `default_message_retention_seconds=86400`, `max_message_retention_seconds=31536000`, `default_gps_interval_seconds=300`, `max_gps_interval_seconds=86400`.

| Field(s) | Meaning |
| --- | --- |
| `IdentityInfo.valid, created_on_boot, public_key[32], last_error` | Public identity status; no private bytes. |
| `NodeSettings.node_name[32]` | Default MeshCore Watch. |
| `NodeSettings.radio` | Default 869618000 Hz / 62500 Hz / SF8 / CR8 / 10 dBm; choose lawful local profile. |
| `NodeSettings.cad_enabled, repeating, share_position` | Defaults true, false, false; repeating unsupported. |
| `NodeSettings.gps_source, manual_position_valid, latitude_e6, longitude_e6` | Source selection, manual validity and integer degrees × 10^6; defaults false/zero. |
| `NodeSettings.rx_delay_milli, airtime_factor_milli` | Defaults 0,1000; scaled native policy. |
| `NodeSettings.manual_add_contacts, telemetry_modes, multi_acks` | Defaults 1,0,0; native contact/telemetry/ACK policy. |
| `NodeSettings.autoadd_config, autoadd_max_hops, path_hash_mode` | Defaults 0; native discovery/path settings. |
| `NodeSettings.message_retention_seconds` | Default 86400 s. |
| `NodeSettings.repeater_retention_seconds` | Default 0 (disabled); 1..31536000 s when enabled. |
| `NodeSettings.repeater_cleanup_interval_seconds` | Default 43200 s; range 60..31536000 s. |
| `NodeSettings.gps_enabled, gps_interval_seconds` | Default false/300 s; acquisition independent of sharing; zero interval continuous if enabled and not On-demand. |
| `NodeSettings.gps_timeout_seconds` | Default 300 s; range 30–900 s. |
| `NodeSettings.gps_on_demand` | Default false; when enabled, On-demand overrides interval selection. |
| `ContactRecord.public_key[32], name[32], type, flags` | Native contact full key/name/type/flags (type default 1). |
| `ContactRecord.out_path_len, out_path[64]` | Encoded hash size/count, not raw byte length; 0xff unknown. |
| `ContactRecord.last_advert_timestamp, lastmod, gps_lat, gps_lon, sync_since` | Native persistent contact advert/modification/location/sync fields; preserve upstream representation. |
| `ChannelConfig.name[32], secret[32], key_length` | Write-only configuration input; key length default 16; do not log secret. |
| `ChannelInfo.used, name[32]` | Sanitized read-only occupancy/name. |
| `StorageStatus.loaded, card_known, release_pending, storage_space_valid` | Dataset, original card and cleanup/space validity. |
| `StorageStatus.storage_used_kib, storage_total_kib` | Cached at last SD access, KiB. |
| `StorageStatus.dirty_files, card_serial` | Dirty mask and original card serial. |
| `StorageStatus.contact_revision, channel_revision, settings_revision` | Collection revision boundaries. |
| `StorageStatus.contact_count, channel_count` | Current counts. |
| `StorageStatus.next_write_us` | Absolute dirty batch deadline; -1 no pending work. |
| `StorageStatus.batches_attempted, batches_succeeded, last_error, cleanup_error` | Persistence results. |
| `StorageStatus.operation_revision, last_operation, operation_result` | Latest executed data operation. |

`DataOperation`: none, reload, settings, upsert_contact, delete_contact, set_channel, delete_channel, set_repeater_retention, set_repeater_cleanup_interval. `DirtyFile : uint8_t` settings_dirty=1, contacts_dirty=2, channels_dirty=4.

## Inbox — [MeshCoreMessage.h](../../meshcore/MeshCoreStorage/include/MeshCoreMessage.h)

`message_text_max=160` bytes. `MessageKind`: direct, signed_direct, channel. `MessageDelivery`: received, queued, transmitted, acknowledged, failed, timed_out. `InboxOperation`: none, mark_message_read, mark_conversation_read, reset_new_counter, set_retention.

| Field(s) | Meaning |
| --- | --- |
| `MessageInfo.id, kind, delivery` | Boot-local message ID, type and actual delivery state. |
| `MessageInfo.outgoing, companion_synced, watch_read, watch_originated` | Independent direction/sync/read/origin flags; outgoing synced means excluded from receive-only sync. |
| `MessageInfo.conversation[32], signed_sender_prefix[4]` | Full private peer or opaque channel ID; original signed sender prefix. |
| `MessageInfo.conversation_name[32], sender_name[32], text[161]` | Names and text; channel retains original sender prefix. |
| `MessageInfo.sender_timestamp, local_utc, local_us` | Native sender timestamp, local UTC and monotonic host time. |
| `MessageInfo.path_len, path[64], snr_db, rssi_dbm` | Encoded path and signal; 0xff unknown path. |
| `ConversationId.channel, key[32]` | Channel discriminator and full private key/opaque boot-local channel identity. |
| `ConversationInfo.id, name[32], latest_message_id, latest_utc, latest_us` | Identity/name and latest insertion metadata. |
| `ConversationInfo.message_count, unread_count, latest_text[161], latest_outgoing, latest_delivery` | Summary and latest message state. |
| `MessageInboxStatus.ready, revision, count, capacity, conversation_count, unread_count, unsynced_count` | Readiness, revision and bounded counts. |
| `MessageInboxStatus.new_messages, evictions, unsynced_evictions, expired` | Counters; new counter separate from unread. |
| `MessageInboxStatus.retention_seconds, next_expiry_us` | Retention and absolute expiry deadline; -1 none. |
| `MessageInboxStatus.received_event_drops, changed_event_drops` | Hint rejection counts. |
| `MessageInboxStatus.operation_revision, last_operation, operation_result` | Latest untracked inbox action result. |

`MessageRecord : MessageInfo` adds owner-only latest_attempt. `MessageSyncCandidate` contains message, channel_slot (0xff sentinel), latest_received_id, BinaryRecord and CliRecord; owner-only sync selection. `MessageSendResult`: flood, expected_ack, timeout_ms, message_id. `MessageConfirmation`: ack, trip_ms, session. These latter structures are internal owner/companion interfaces, not application send targets. See [Messaging](Messaging.md).

## Companion — [CompanionStatus.h](../../meshcore/MeshCoreCompanion/include/CompanionStatus.h)

`CompanionOperation`: none, start, stop.

| Field(s) | Meaning |
| --- | --- |
| `active, advertising, connected, authenticated, ready` | Stack and link/protocol readiness flags. |
| `protocol_blocked, hardware_fault, mtu` | Session/hardware conditions and MTU. |
| `connection_generation, session_generation` | Link and session invalidation boundaries. |
| `frames_received, responses_queued, responses_failed` | Protocol frame counters. |
| `transport_tx_failed, transport_tx_submitted` | Transport discard/submission counters; not phone ACK. |
| `last_error, operation_result, last_operation, operation_revision` | Latest execution result. |
| `sync_submitted, sync_marked, sync_missing, sync_aborted, waiting_submitted, data_push_dropped` | Host-submission/sync/push outcomes. |

## Engine — [EngineStatus.h](../../meshcore/MeshCoreEngine/include/EngineStatus.h)

| Field(s) | Meaning |
| --- | --- |
| `initialized, messaging_ready, advertisements_ready, last_error` | Engine availability. |
| `dataset_revision, contact_count, channel_count, psram_bytes` | Dataset/memory snapshot. |
| `valid_rx, malformed_rx, duplicate_rx, pool_exhaustions, pool_invalid_operations, blocked_tx` | Native RX/pool/CAD outcomes. |
| `adverts_accepted, adverts_rejected, adverts_queued, adverts_sent, adverts_failed, discovery_dropped, advert_paths` | Advert/discovery counters/cache count. |
| `messages_received, message_duplicates, messages_rejected, messages_queued, messages_sent, messages_failed, acks_matched, ack_timeouts` | Text message and native ACK outcomes. |
| `inbox_count, inbox_capacity, inbox_evictions, inbox_unsynced_evictions, confirmation_dropped` | Inbox and confirmation limits. |
| `pool_capacity, pool_free, pool_high_water` | Native packet pool statistics. |
| `advanced_queued, advanced_completed, advanced_timeouts, advanced_cancelled, advanced_tx_failed` | Advanced request lifecycle. |
| `keepalives_queued, keepalives_acked, signed_adverts, active_connections, advanced_pending` | Advanced/cache/connection state. |
| `binary_pending, data_push_pending, binary_evictions, data_push_dropped, binary_received` | Binary/push repository counters. |
| `cli_pending, anonymous_peer_active, cli_received, cli_evictions, cli_queued` | CLI/transient peer state. |
| `data_tx_queued, tx_flood_completed, tx_direct_completed` | Native data TX counters. |

## Platform callback types

[CompanionPlatform.h](../../meshcore/MeshCoreCompanion/include/CompanionPlatform.h) defines `CompanionPosition` (valid, altitude_valid, latitude_e6, longitude_e6, altitude_mm), `CompanionPlatform` function pointers for UTC read/time request/result, battery, position, temperature, confirmed local power-off, local GPS status/one-shot/sync commands and private BLE local GPS position. `select_position` validates current source/share/manual policy and never falls back from GPS. These are framework bindings, not UI entry points. Other lower-level wire, engine and storage types are documented in the [protocol/engine references](README.md) and their linked source headers.
