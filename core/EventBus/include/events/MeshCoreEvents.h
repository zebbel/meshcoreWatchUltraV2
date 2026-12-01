#pragma once
#include <stdint.h>

namespace events {
    // Best-effort notification; retrieve an independent copy by ID.
    struct MessageReceived { uint64_t message_id; };
    struct MessageInboxChanged { uint32_t revision; };
    // Worker infrastructure initialized; no implication of radio/network readiness.
    struct MeshCoreReady {};
}
