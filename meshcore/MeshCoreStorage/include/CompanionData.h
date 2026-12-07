#pragma once
#include <stddef.h>
#include <stdint.h>
namespace meshcore {
    // Boot-local binary IDs occupy a separate namespace from text inbox IDs.
    constexpr uint64_t binary_id_mask=uint64_t(1)<<63;
    constexpr uint64_t cli_id_mask=uint64_t(1)<<62;
    constexpr size_t binary_payload_max=165;
    // Upstream v1.19.0 CLI replies can include a three-byte reflected prefix
    // in addition to the ordinary 160-byte text budget. Boot-local storage only.
    constexpr size_t cli_command_text_max=160;
    constexpr size_t cli_reflected_prefix_max=3;
    constexpr size_t cli_text_max=cli_command_text_max+cli_reflected_prefix_max;
    // Protocol v14: CLI_DATA (1) can carry replies; CLI_COMMAND (3) is bounded
    // by MAX_TEXT_LEN. Outgoing sendCommandData retains its 160-byte limit.
    constexpr size_t cli_record_text_limit(uint8_t type){return type==1?cli_text_max:cli_command_text_max;}
    struct CliRecord {
        uint64_t id=0,text_before_id=0,binary_before_sequence=0;
        uint8_t peer[32]{};
        uint32_t sender_timestamp=0;
        uint8_t type=0,path_len=0xff,length=0;
        int8_t snr_q4=0;
        char text[cli_text_max+1]{};
    };
    struct BinaryRecord {
        uint64_t id=0, text_before_id=0;
        uint8_t channel[32]{}; // opaque boot-local HMAC identity, not PSK
        uint16_t type=0;
        uint8_t length=0,path_len=0xff;
        int8_t snr_q4=0;
        uint8_t payload[binary_payload_max]{};
    };
    struct CompanionDataStats {
        uint16_t error_flags=0;
        uint8_t outbound=0;
        uint32_t sent_flood=0,sent_direct=0,recv_flood=0,recv_direct=0;
    };
}
