#pragma once
#include <stdint.h>
namespace meshcore::power {
    // Caller already holds the MeshCore state mutex.
    bool admission_frozen_locked();
    // Owner-only, no synchronous calls into Main.
    bool admission_frozen();
    bool owner_step(); // true: coordinated lifecycle handles this pass
    bool owner_parked();
    int64_t owner_deadline(); // -1 when no drain deadline
}
