#pragma once
#include <stddef.h>
#include <stdint.h>
#ifndef MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS
#define MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS (30 * 60)
#endif
namespace meshcore::storage_config {
    constexpr uint32_t write_interval_seconds = MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS;
    static_assert(MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS > 0);
    constexpr size_t max_contacts = 400;
    constexpr size_t max_channels = 40;
}
