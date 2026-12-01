#pragma once
#include "MeshCoreData.h"

namespace meshcore {
    enum class DiscoveryKind : uint8_t { stored=0x80, path_updated=0x81, discovered=0x8a, removed=0x8f, full=0x90 };
    struct DiscoveryEvent {
        DiscoveryKind kind=DiscoveryKind::stored;
        ContactRecord contact{};
    };
    struct AdvertPath {
        uint8_t public_key[32]{};
        uint8_t path_len=0, path[64]{}; // encoded hash size/count
        uint32_t received_utc=0, advert_timestamp=0;
        int64_t received_us=0; // monotonic eviction, even when UTC changes
        float snr_db=0, rssi_dbm=0;
    };
}
