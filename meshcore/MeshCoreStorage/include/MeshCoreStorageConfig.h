#pragma once
#include <stddef.h>
#include <stdint.h>


namespace meshcore::storage_config {
    constexpr uint32_t write_interval_seconds = 10 * 60;
    constexpr size_t max_contacts = 400;
    constexpr size_t max_channels = 40;
}
