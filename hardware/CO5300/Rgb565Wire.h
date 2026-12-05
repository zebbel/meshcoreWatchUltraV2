#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hardware::co5300::detail {
// ESP32-S3 is little endian; the panel wire format is high byte first.
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("O2")))
#endif
inline void swap_rgb565_wire(uint8_t *dst, size_t count)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    size_t i = 0;
    if ((reinterpret_cast<uintptr_t>(dst) & 3u) == 0) {
        auto *d = static_cast<uint8_t *>(__builtin_assume_aligned(dst, 4));
        for (; count - i >= 2; i += 2) {
            uint32_t pair;
            memcpy(&pair, d + 2 * i, sizeof(pair));
            pair = ((pair & 0x00ff00ffu) << 8) | ((pair & 0xff00ff00u) >> 8);
            memcpy(d + 2 * i, &pair, sizeof(pair));
        }
    }
    for (; i < count; ++i) {
        const uint8_t low = dst[2 * i];
        dst[2 * i] = dst[2 * i + 1];
        dst[2 * i + 1] = low;
    }
#else
    (void)dst; (void)count;
#endif
}
inline void copy_rgb565_wire(uint8_t *dst, const uint16_t *src, size_t count)
{
    memcpy(dst, src, count * sizeof(uint16_t));
    swap_rgb565_wire(dst, count);
}
}
