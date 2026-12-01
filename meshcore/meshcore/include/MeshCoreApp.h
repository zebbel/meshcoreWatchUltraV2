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
    constexpr size_t message_page_capacity=16;
    MessageInboxStatus get_inbox_status();
    bool get_conversation(size_t index,uint32_t revision,ConversationInfo &out);
    bool get_message(uint64_t message_id,MessageInfo &out);
    bool get_messages(const ConversationId &conversation,uint64_t before_id,MessageInfo *out,size_t capacity,uint32_t revision,size_t &written);
    // Queue acceptance only. See inbox operation revision/result for execution.
    // Read changes never mark companion sync; reset never changes read state.
    esp_err_t mark_message_read(uint64_t message_id);
    esp_err_t mark_conversation_read(const ConversationId &conversation);
    esp_err_t reset_new_message_counter();
    esp_err_t set_message_retention(uint32_t seconds);
    // events::MessageReceived carries a stable 64-bit ID for each new RX record.
    // events::MessageInboxChanged carries the current revision, coalesced per owner pass.
    // Best-effort publication outside the state lock; drops counted, getters authoritative.
    // Publishes events::MeshCoreReady (events/MeshCoreEvents.h) once from the worker
    // after initial dataset load and automatic radio/BLE startup attempts. EventBus dispatches in Main; on overflow
    // the persistent state remains authoritative. No ISR publication or automatic retry.
}
