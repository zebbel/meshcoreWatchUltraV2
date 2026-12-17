#pragma once

#include "MIA_M10Q.h"
#include <stddef.h>
#include <stdint.h>

namespace hardware::gps::detail {
    constexpr uint8_t nav_class = 0x01, pvt_id = 0x07, sat_id = 0x35;
    constexpr uint8_t cfg_class = 0x06, valset_id = 0x8a;
    constexpr uint8_t ack_class = 0x05, ack_id = 0x01, nak_id = 0x00;
    constexpr size_t pvt_size = 92;
    constexpr size_t sat_header_size = 8, sat_record_size = 12;
    constexpr size_t max_payload = sat_header_size + 255 * sat_record_size;

    struct Frame {
        uint8_t cls = 0, id = 0;
        uint16_t size = 0;
        uint8_t payload[max_payload]{};
    };
    enum class ParseResult { none, frame, checksum_error, oversize };
    class Parser {
    public:
        ParseResult feed(uint8_t byte);
        void reset();
        bool at_boundary() const { return step_==Step::sync1; }
        const Frame &frame() const { return frame_; }
    private:
        enum class Step { sync1, sync2, cls, id, len_lo, len_hi, payload, check_a, check_b };
        void add_checksum(uint8_t byte);
        void resync(uint8_t byte);
        Step step_ = Step::sync1;
        Frame frame_{};
        uint16_t index_ = 0;
        uint8_t a_ = 0, b_ = 0;
    };
    struct Pvt {
        FixType fix = FixType::none;
        uint8_t satellites = 0;
        uint32_t epoch_ms = 0;
        Position position{};
        Utc utc{};
    };
    // Strict M10 NAV-PVT length; independent validity of position and UTC.
    bool decode_pvt(const Frame &frame, int64_t received_at_us, Pvt &out);
    bool decode_sat(const Frame &frame, int64_t received_at_us, SatelliteStatus &out);
    // Writes UBX-CFG-VALSET (RAM only). Returns frame length, zero if capacity insufficient.
    size_t build_configuration(uint8_t *out, size_t capacity, bool streaming=false);
    // Select only the automatic NAV-PVT output rate without changing the navigation engine.
    size_t build_pvt_output_configuration(uint8_t *out, size_t capacity, bool enabled);
    // Zero-length UBX request for a periodic/polled message.
    constexpr size_t poll_size = 8;
    size_t build_poll(uint8_t *out, size_t capacity, uint8_t cls, uint8_t id);
}
