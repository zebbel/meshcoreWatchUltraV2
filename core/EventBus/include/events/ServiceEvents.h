#pragma once
#include <stdint.h>

namespace events {
    // Usable service position became available/unavailable, not per-PVT events.
    struct GpsFixAcquired {};
    struct GpsFixLost {};
    // Coalesced status/validity hint. Retrieve the latest service snapshot.
    struct GpsStatusChanged { uint32_t revision; };
}
