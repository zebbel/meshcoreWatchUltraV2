#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <algorithm>

namespace meshcore::native_wire {
    // Little-endian native storage and companion frames. Callers validate sizes.
    inline uint16_t get16(const uint8_t *p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
    inline uint32_t get32(const uint8_t *p) {
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    }
    inline void put16(uint8_t *p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
    inline void put32(uint8_t *p, uint32_t v) { for(unsigned i=0; i<4; ++i) p[i] = uint8_t(v >> (8*i)); }
    inline int32_t get_i32(const uint8_t *p) {
        const auto v = get32(p);
        int32_t out;
        std::memcpy(&out, &v, sizeof(out));
        return out;
    }
    // Zero-padded fields, including a terminating NUL. No truncation of raw keys.
    inline void fixed_text(uint8_t *p, size_t n, const char *s) {
        if(!n) return;
        std::memset(p, 0, n);
        if(s) std::memcpy(p, s, std::min(n-1, std::strlen(s)));
    }
    // v14 route: top two bits encode hash width minus one, low six the count.
    // The unknown-route sentinel is accepted only by stored-path callers.
    constexpr size_t path_size(uint8_t encoded) { return size_t((encoded >> 6)+1) * (encoded & 63); }
    constexpr bool valid_path(uint8_t encoded, size_t cap=64) { return (encoded >> 6) < 3 && path_size(encoded) <= cap; }
    constexpr bool valid_stored_path(uint8_t encoded, size_t cap=64) { return encoded == 0xff || valid_path(encoded, cap); }
    inline bool path_bytes(uint8_t encoded, size_t &bytes, size_t cap=64) {
        bytes = path_size(encoded);
        return (encoded >> 6) < 3 && bytes <= cap;
    }
}
