#pragma once
#include "MeshCoreStorageConfig.h"
#include "RadioConfig.h"
#include <stdint.h>
#include <stddef.h>

namespace meshcore {
    struct IdentityInfo {
        bool valid = false, created_on_boot = false;
        uint8_t public_key[32]{};
        esp_err_t last_error = ESP_OK;
    };
    constexpr uint32_t default_message_retention_seconds = 24 * 60 * 60;
    constexpr uint32_t max_message_retention_seconds = 365 * 24 * 60 * 60;
    constexpr uint32_t default_gps_interval_seconds = 300;
    constexpr uint32_t max_gps_interval_seconds = 86400;
    constexpr uint32_t default_gps_timeout_seconds = 300;
    constexpr uint32_t min_gps_timeout_seconds = 30;
    constexpr uint32_t max_gps_timeout_seconds = 900;
    constexpr uint32_t max_repeater_retention_seconds = 365 * 24 * 60 * 60;
    constexpr uint32_t default_repeater_cleanup_interval_seconds = 12 * 60 * 60;
    constexpr uint32_t min_repeater_cleanup_interval_seconds = 60;
    constexpr uint32_t max_repeater_cleanup_interval_seconds = 365 * 24 * 60 * 60;
    struct NodeSettings {
        char node_name[32] = "MeshCore Watch";
        RadioConfig radio{869618000, 62500, 8, 8, 10};
        bool cad_enabled = true, repeating = false, share_position = false;
        // Location policy: share_position=false disables sharing; when enabled,
        // gps_source selects cached GNSS rather than configured manual coordinates.
        bool gps_source = false, manual_position_valid = false;
        int32_t latitude_e6 = 0, longitude_e6 = 0;
        uint32_t rx_delay_milli = 0, airtime_factor_milli = 1000;
        uint8_t manual_add_contacts = 1, telemetry_modes = 0, multi_acks = 0;
        uint8_t autoadd_config = 0, autoadd_max_hops = 0, path_hash_mode = 0;
        uint32_t message_retention_seconds = default_message_retention_seconds;
        // Acquisition policy, independent of gps_source and share_position.
        bool gps_enabled = false;
        uint32_t gps_interval_seconds = default_gps_interval_seconds;
        // Local contact lastmod age; zero retention disables automatic removal.
        uint32_t repeater_retention_seconds = 0;
        uint32_t repeater_cleanup_interval_seconds = default_repeater_cleanup_interval_seconds;
        uint32_t gps_timeout_seconds = default_gps_timeout_seconds;
        bool gps_on_demand = false; // Saved third mode; interval retained for periodic mode.
    };
    // Native value representation of upstream persistent ContactInfo fields.
    // out_path_len is the encoded hash-size/count, not a byte count; 0xff unknown.
    // Shared-secret caches are deliberately not part of this record.
    struct ContactRecord {
        uint8_t public_key[32]{};
        char name[32]{};
        uint8_t type = 1, flags = 0, out_path_len = 0xff;
        uint8_t out_path[64]{};
        uint32_t last_advert_timestamp = 0, lastmod = 0;
        int32_t gps_lat = 0, gps_lon = 0;
        uint32_t sync_since = 0;
    };
    struct ChannelConfig {
        char name[32]{};
        uint8_t secret[32]{};
        uint8_t key_length = 16;
    };
    // No channel key in public read snapshots.
    struct ChannelInfo { bool used = false; char name[32]{}; };
    enum class DataOperation : uint8_t { none, reload, settings, upsert_contact, delete_contact, set_channel, delete_channel,
        set_repeater_retention, set_repeater_cleanup_interval };
    enum DirtyFile : uint8_t { settings_dirty = 1, contacts_dirty = 2, channels_dirty = 4 };
    struct StorageStatus {
        bool loaded = false, card_known = false;
        bool release_pending = false;
        bool storage_space_valid = false; // cached at last SD access
        uint32_t storage_used_kib = 0, storage_total_kib = 0;
        uint8_t dirty_files = 0;
        uint32_t card_serial = 0, contact_revision = 0, channel_revision = 0, settings_revision = 0;
        size_t contact_count = 0, channel_count = 0;
        int64_t next_write_us = -1; // absolute monotonic deadline; -1 no pending work
        uint32_t batches_attempted = 0, batches_succeeded = 0;
        esp_err_t last_error = ESP_OK, cleanup_error = ESP_OK;
        uint32_t operation_revision = 0;
        DataOperation last_operation = DataOperation::none;
        esp_err_t operation_result = ESP_OK;
    };
}
