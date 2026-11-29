#pragma once
#include <stdint.h>

namespace events {
    struct MessageReceived { uint32_t message_id; };
    // Worker infrastructure initialized; no implication of radio/network readiness.
    struct MeshCoreReady {};
}
