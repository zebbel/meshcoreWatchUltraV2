#pragma once
#include "MeshCoreData.h"
#include <Identity.h>

namespace meshcore::storage {
    // Owner-only creation. Missing is distinct from a malformed/read-error record.
    esp_err_t load_identity(mesh::LocalIdentity &identity);
    esp_err_t load_or_create_identity(mesh::LocalIdentity &identity, mesh::RNG &rng, IdentityInfo &info);
}
