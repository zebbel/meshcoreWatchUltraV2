#pragma once
#include "esp_err.h"
#include <cstdint>
namespace hardware::bluetooth {
    // Owner task only. Records the authenticated peer of a sole registered
    // service. No-op when that exact peer was already recorded. Shared/unknown
    // scope cannot be used for destructive recovery. No address/key logging.
    esp_err_t remember_exclusive_bond(const char *consumer,uint32_t generation);
    // Active exclusive, authenticated session: verify all existing security
    // records are classified before committing a destructive reset journal.
    esp_err_t verify_exclusive_bonds(const char *consumer);
    // Boot only, controller off and no registered services. Erases only the
    // recorded peer addresses using NimBLE's peer-specific storage API.
    esp_err_t forget_exclusive_bonds(const char *consumer);
}
