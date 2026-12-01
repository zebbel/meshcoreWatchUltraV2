#pragma once
#include <stddef.h>
#include <stdint.h>

namespace meshcore {
    // Owner-only records for 4.6.3. No public message retrieval or SD format yet.
    constexpr size_t message_text_max=160;
    enum class MessageKind : uint8_t { direct, signed_direct, channel };
    enum class MessageDelivery : uint8_t { received, queued, transmitted, acknowledged, failed, timed_out };
    struct MessageRecord {
        uint64_t id=0;
        MessageKind kind=MessageKind::direct;
        MessageDelivery delivery=MessageDelivery::received;
        bool outgoing=false, companion_synced=false, watch_read=false;
        // Complete peer key for private messages; boot-stable opaque ID for channels.
        uint8_t conversation[32]{}, signed_sender_prefix[4]{};
        char conversation_name[32]{}, sender_name[32]{};
        // Channel text retains exact upstream "sender: text" representation.
        char text[message_text_max+1]{};
        uint32_t sender_timestamp=0, local_utc=0;
        int64_t local_us=0;
        uint8_t path_len=0xff, path[64]{};
        float snr_db=0, rssi_dbm=0;
        uint64_t latest_attempt=0;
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
