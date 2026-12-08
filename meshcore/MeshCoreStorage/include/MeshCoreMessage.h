#pragma once
#include "esp_err.h"
#include "CompanionData.h"
#include <stddef.h>
#include <stdint.h>

namespace meshcore {
    // Volatile public message copies. No SD message format.
    constexpr size_t message_text_max=160;
    constexpr size_t message_page_capacity=16;
    enum class MessageKind : uint8_t { direct, signed_direct, channel };
    enum class MessageDelivery : uint8_t { received, queued, transmitted, acknowledged, failed, timed_out };
    struct MessageInfo {
        uint64_t id=0;
        MessageKind kind=MessageKind::direct;
        MessageDelivery delivery=MessageDelivery::received;
        bool outgoing=false, companion_synced=false, watch_read=false;
        // Local application origin, not a received message or a phone send.
        // In 4.7.3 companion_synced on outgoing records means excluded from
        // receive-only sync, not proof of phone history delivery.
        bool watch_originated=false;
        // Complete peer key for private messages; boot-stable opaque ID for channels.
        uint8_t conversation[32]{}, signed_sender_prefix[4]{};
        char conversation_name[32]{}, sender_name[32]{};
        // Channel text retains exact upstream "sender: text" representation.
        char text[message_text_max+1]{};
        uint32_t sender_timestamp=0, local_utc=0;
        int64_t local_us=0;
        uint8_t path_len=0xff, path[64]{};
        float snr_db=0, rssi_dbm=0;
    };
    // Owner-only attempt metadata is not exposed by the public getters.
    struct MessageRecord : MessageInfo { uint64_t latest_attempt=0; };
    struct ConversationId {
        bool channel=false;
        uint8_t key[32]{};
    };
    struct ConversationInfo {
        ConversationId id{};
        char name[32]{};
        uint64_t latest_message_id=0;
        uint32_t latest_utc=0;
        int64_t latest_us=0;
        size_t message_count=0, unread_count=0;
        char latest_text[message_text_max+1]{};
        bool latest_outgoing=false;
        MessageDelivery latest_delivery=MessageDelivery::received;
    };
    enum class InboxOperation : uint8_t { none, mark_message_read, mark_conversation_read, reset_new_counter, set_retention };
    struct MessageInboxStatus {
        bool ready=false;
        uint32_t revision=0;
        size_t count=0, capacity=0, conversation_count=0, unread_count=0, unsynced_count=0;
        uint32_t new_messages=0, evictions=0, unsynced_evictions=0, expired=0;
        uint32_t retention_seconds=86400;
        int64_t next_expiry_us=-1;
        uint32_t received_event_drops=0, changed_event_drops=0;
        uint32_t operation_revision=0;
        InboxOperation last_operation=InboxOperation::none;
        esp_err_t operation_result=ESP_OK;
    };
    // Owner-only sync selection; slot resolved from the current channel key.
    struct MessageSyncCandidate {
        MessageInfo message{};
        uint8_t channel_slot=0xff;
        uint64_t latest_received_id=0;
        BinaryRecord binary{}; // binary.id nonzero selects response 27
        CliRecord cli{}; // CLI types 1/3, independent of text conversations
    };
    struct MessageSendResult {
        bool flood=false;
        uint32_t expected_ack=0, timeout_ms=0;
        uint64_t message_id=0;
    };
    struct MessageConfirmation {
        uint32_t ack=0, trip_ms=0, session=0;
    };
}
