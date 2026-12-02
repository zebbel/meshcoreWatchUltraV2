#pragma once
#include <stddef.h>
#include <stdint.h>
namespace meshcore {
    // Owner-only bounded binary result, never a borrowed packet/contact pointer.
    struct AdvancedFrame { uint32_t session=0; uint16_t length=0; uint8_t bytes[258]{}; };
}
