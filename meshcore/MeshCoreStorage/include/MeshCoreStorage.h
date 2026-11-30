#pragma once
#include "MeshCoreData.h"

namespace meshcore::storage {
    // Single owner. Public application snapshots are coordinated by MeshCoreTask.
    // No locks, tasks, timers, events or radio calls inside filesystem sessions.
    struct ScopeConfig { char name[31]{}; uint8_t key[16]{}; };
    class Store {
    public:
        esp_err_t load(int64_t now_us); // first load or explicit retry, never replaces live data
        void service(int64_t now_us); // only does I/O when absolute deadline is due
        StorageStatus status() const { return status_; }
        int64_t deadline_us() const { return status_.next_write_us; }
        const NodeSettings &settings() const { return settings_; }
        const ScopeConfig &scope() const { return scope_; } // owner only
        esp_err_t set_scope(const ScopeConfig &value, int64_t now_us);
        bool contact_at(size_t index, ContactRecord &out) const;
        bool channel_at(size_t index, ChannelConfig &out) const; // owner only
        bool channel_info(size_t index, ChannelInfo &out) const;
        static bool valid_settings(const NodeSettings &value);
        esp_err_t set_settings(const NodeSettings &value, int64_t now_us);
        esp_err_t upsert_contact(const ContactRecord &value, int64_t now_us);
        esp_err_t delete_contact(const uint8_t public_key[32], int64_t now_us);
        esp_err_t set_channel(size_t index, const ChannelConfig &value, int64_t now_us);
        esp_err_t delete_channel(size_t index, int64_t now_us);
    private:
        struct ChannelSlot { bool used = false; ChannelConfig config{}; };
        NodeSettings settings_{};
        ScopeConfig scope_{};
        ContactRecord contacts_[storage_config::max_contacts]{};
        ChannelSlot channels_[storage_config::max_channels]{};
        StorageStatus status_{};
        bool request_held_ = false;
        void mark(uint8_t files, int64_t now_us);
        esp_err_t request_sd();
        void release_sd(int64_t now_us);
        esp_err_t load_files(uint8_t &missing);
        esp_err_t load_settings();
        esp_err_t load_contacts();
        esp_err_t load_channels();
        esp_err_t save_settings() const;
        esp_err_t save_contacts() const;
        esp_err_t save_channels() const;
        void recount_channels();
        void update_space(); // only in an open SD session
        size_t find_contact(const uint8_t key[32]) const;
    };
}
