#pragma once
#include <stdint.h>

namespace events {
    // Best-effort notification; retrieve an independent copy by ID.
    struct MessageReceived { uint64_t message_id; };
    struct MessageInboxChanged { uint32_t revision; };
    // Worker infrastructure initialized; no implication of radio/network readiness.
    struct MeshCoreReady {};
    // Coalesced status hint. Read ApplicationStatus, not this event as state.
    struct MeshCoreStateChanged { uint32_t revision; };
    // Coalesced dataset hint. Read storage collection revisions from snapshot.
    struct MeshCoreDataChanged { uint32_t revision; };
    // One best-effort hint per recorded tracked execution. The bounded result
    // ledger remains authoritative; this ID can expire before dispatch.
    struct MeshCoreCommandCompleted { uint64_t command_id; };
}
