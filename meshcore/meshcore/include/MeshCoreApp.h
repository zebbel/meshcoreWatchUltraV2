#pragma once
#include "esp_err.h"
#include "RadioConfig.h"
#include "MeshCoreData.h"
#include "MeshCoreMessage.h"
#include "CompanionPlatform.h"
#include "CompanionStatus.h"
#include "EngineStatus.h"
#include <stdint.h>
#include <stddef.h>

namespace meshcore {
    enum class State : uint8_t { off, waiting_for_startup, initializing, ready, fault };
    struct Status {
        State state = State::off;
        esp_err_t last_error = ESP_OK;
        size_t commands_pending = 0;
        uint32_t commands_accepted = 0, commands_processed = 0, commands_rejected = 0;
        uint32_t stack_high_watermark_bytes = 0;
        bool ready_event_queued = false;
        bool runtime_ready = false; // identity, SD dataset, startup attempts complete
        size_t runtime_psram_bytes = 0;
        EngineStatus engine{}; // advertisements and live messaging status
        uint32_t advert_operation_revision=0;
        esp_err_t advert_operation_result=ESP_OK;
    };
    // Event hints can be lost/coalesced. Re-read state on activation/resume
    // and during normal UI refresh; no periodic wake is added to the owner.
    struct ApplicationEventStatus {
        uint32_t state_revision=0; // latest coalesced state notification attempt
        uint32_t data_revision=0; // latest coalesced collection notification attempt
        uint64_t last_completed_command=0; // latest recorded tracked result
        uint32_t state_event_drops=0, data_event_drops=0, command_event_drops=0;
    };
    // Read-only application overview. Subsystem status values are the latest
    // published samples, not necessarily measured at the same instant.
    // Collection revisions and inbox fields share the state-lock boundary.
    struct ApplicationStatus {
        Status mesh{};
        RadioStatus radio{};
        CompanionStatus companion{};
        IdentityInfo identity{};
        StorageStatus storage{};
        MessageInboxStatus inbox{};
        char node_name[32]{};
        bool node_name_valid=false;
        bool channel_recipients_ready=false;
        ApplicationEventStatus events{};
    };
    // Slot is supplied by the caller; an unused slot has used=false and an
    // empty conversation. The opaque ID matches channel messages in the inbox.
    // It is boot-local and follows the original key, not the slot or name.
    struct ChannelRecipient {
        bool used=false;
        char name[32]{};
        ConversationId conversation{};
    };
    // Task context after init(); one bounded copy, no hardware I/O or crypto.
    // Works while starting, faulted, without SD, or without Bluetooth.
    void get_application_status(ApplicationStatus &out);
    // Task context after init(); use storage.channel_revision from a snapshot.
    // True includes an unused slot; false leaves out unchanged (stale revision,
    // cache not current, invalid slot or runtime not ready). Iterate all
    // storage_config::max_channels slots, not the occupied channel count.
    bool get_channel_recipient(size_t slot,uint32_t revision,ChannelRecipient &out);
    // Main-only initialization; no wait for the worker. loop does not run protocol work.
    void init(const CompanionPlatform &platform = {});
    // Services binds before Startup release; worker copies callbacks after barrier.
    esp_err_t configure_companion_platform(const CompanionPlatform &platform);
    // Main-side platform completion notification; task context only.
    void notify_companion_platform();
    void loop();
    // Task-safe bounded copies. State::ready permits initial SD reload;
    // is_ready() means the complete dataset is loaded and startup attempted.
    // LoRa and BLE readiness remain independent; no smartphone required.
    Status get_status();
    bool is_ready();
    // Queue acceptance only. Check RadioStatus.operation_revision/result after execution.
    esp_err_t configure_radio(const RadioConfig &config);
    esp_err_t start_radio();
    esp_err_t stop_radio();
    esp_err_t restart_radio();
    // Queue acceptance only; inspect advert_operation_revision/result and engine TX counters.
    esp_err_t send_advertisement(bool flood=false);
    RadioStatus get_radio_status();
    esp_err_t start_companion();
    esp_err_t stop_companion();
    CompanionStatus get_companion_status();
    // Returns false if no profile is currently applied to hardware.
    bool get_radio_config(RadioConfig &config);
    // Queue acceptance only. StorageStatus records latest executed data command.
    // A card missing at startup requires explicit reload after insertion. No live
    // dataset replacement or SD write occurs until successful initial load.
    esp_err_t reload_storage();
    IdentityInfo get_identity();
    StorageStatus get_storage_status();
    bool get_settings(NodeSettings &settings);
    esp_err_t set_settings(const NodeSettings &settings);
    // Field-specific, queue acceptance only; read settings/storage status for
    // execution and SD batch completion. Zero retention disables cleanup.
    esp_err_t set_repeater_retention(uint32_t seconds);
    esp_err_t set_repeater_cleanup_interval(uint32_t seconds);
    esp_err_t upsert_contact(const ContactRecord &contact);
    esp_err_t delete_contact(const uint8_t public_key[32]);
    esp_err_t set_channel(size_t index, const ChannelConfig &channel);
    esp_err_t delete_channel(size_t index);
    // Read a bounded copy at the supplied collection revision. Contacts use a
    // dense list; channel slots are stable. No private identity/channel secrets.
    bool get_contact(size_t index, uint32_t revision, ContactRecord &contact);
    bool get_channel(size_t index, uint32_t revision, ChannelInfo &channel);
    // Volatile inbox. IDs/cursors and opaque channel IDs are valid only in this boot.
    // Conversation order and pages are newest insertion first, not sender UTC.
    // A stale revision returns false; empty valid pages return true with written=0.
    // All copies are bounded; caller owns the output buffers (maximum 16 messages).
    MessageInboxStatus get_inbox_status();
    bool get_conversation(size_t index,uint32_t revision,ConversationInfo &out);
    bool get_message(uint64_t message_id,MessageInfo &out);
    bool get_messages(const ConversationId &conversation,uint64_t before_id,MessageInfo *out,size_t capacity,uint32_t revision,size_t &written);
    // Boot-local correlation for application commands. Zero is never issued.
    using CommandId=uint64_t;
    enum class CommandState : uint8_t { pending, succeeded, failed };
    struct CommandResult {
        CommandId id=0;
        CommandState state=CommandState::pending;
        esp_err_t result=ESP_OK; // meaningful only when state is terminal
        uint64_t message_id=0; // nonzero for a successfully queued local send
    };
    // Shared fixed capacity for pending and completed results. Pending entries
    // cannot be evicted. A later accepted tracked command can evict the oldest
    // completed entry. Lookup false (unknown/expired ID) leaves out unchanged.
    constexpr size_t command_result_capacity=32;
    bool get_command_result(CommandId id,CommandResult &out);
    // Copy text bytes (1..message_text_max, no embedded NUL). Channel text
    // must also fit the current node-name prefix, checked by the owner.
    // Accepts only a full public key or a boot-local channel conversation ID.
    // ESP_OK means mailbox acceptance; a succeeded result has message_id != 0
    // and means queued for RF, not transmitted or acknowledged. Query the
    // existing inbox delivery state. No phone or Bluetooth session required.
    // Outgoing phone-history synchronization is deferred (protocol v14).
    // No automatic retries or template policy.
    esp_err_t send_private_message(const uint8_t public_key[32],const char *text,size_t length,CommandId &out_id);
    esp_err_t send_channel_message(const ConversationId &channel,const char *text,size_t length,CommandId &out_id);
    // Tracked overloads: success means accepted; out_id is zero on rejection.
    // Read changes never consume messages or mark them companion-synced.
    esp_err_t mark_message_read(uint64_t message_id,CommandId &out_id);
    esp_err_t mark_conversation_read(const ConversationId &conversation,CommandId &out_id);
    esp_err_t reset_new_message_counter(CommandId &out_id);
    // Queue acceptance only. See inbox operation revision/result for execution.
    // Read changes never mark companion sync; reset never changes read state.
    esp_err_t mark_message_read(uint64_t message_id);
    esp_err_t mark_conversation_read(const ConversationId &conversation);
    esp_err_t reset_new_message_counter();
    esp_err_t set_message_retention(uint32_t seconds);
    // events::MessageReceived carries a stable 64-bit ID for each new RX record.
    // events::MessageInboxChanged carries the current revision, coalesced per owner pass.
    // MeshCoreStateChanged / MeshCoreDataChanged: coalesced published-state
    // hints; compare revisions and refresh from getters. Transient TX/RX and
    // packet counters do not trigger status events. MeshCoreCommandCompleted
    // identifies a recorded tracked execution, not RF delivery.
    // All are best-effort outside the state lock; drops counted, getters authoritative.
    // Publishes events::MeshCoreReady (events/MeshCoreEvents.h) once from the worker
    // after initial dataset load and automatic radio/BLE startup attempts. EventBus dispatches in Main; on overflow
    // the persistent state remains authoritative. No ISR publication or automatic retry.
}
