#pragma once
#include "MeshCoreData.h"

namespace meshcore::storage {
    struct ScopeConfig { char name[31]{}; uint8_t key[16]{}; };
    // Owner-only serialization interface. The live engine owns the records;
    // storage never allocates a second contact or channel database.
    class Dataset {
    public:
        virtual bool reset_dataset() = 0;
        virtual size_t contact_count() const = 0;
        virtual bool read_contact(size_t index, ContactRecord &out) const = 0;
        virtual bool write_contact(const ContactRecord &value) = 0;
        virtual bool erase_contact(const uint8_t key[32]) = 0;
        virtual bool read_channel(size_t index, ChannelConfig &out) const = 0;
        virtual bool write_channel(size_t index, const ChannelConfig *value) = 0;
    protected:
        ~Dataset() = default;
    };
    class Store {
    public:
        void bind(Dataset &dataset){ dataset_=&dataset; }
        esp_err_t load(int64_t now_us);
        void service(int64_t now_us);
        esp_err_t flush(int64_t now_us);
        // Owner-only read-only mount/serial check after exclusive raw access.
        // Never reload or write the live dataset. Cleanup is retryable.
        esp_err_t verify_card(int64_t now_us);
        StorageStatus status() const { return status_; }
        int64_t deadline_us() const { return status_.next_write_us; }
        const NodeSettings &settings() const { return settings_; }
        const ScopeConfig &scope() const { return scope_; }
        esp_err_t set_scope(const ScopeConfig &value, int64_t now_us);
        bool contact_at(size_t index, ContactRecord &out) const;
        bool channel_at(size_t index, ChannelConfig &out) const;
        bool channel_info(size_t index, ChannelInfo &out) const;
        static bool valid_settings(const NodeSettings &value);
        static bool valid_contact(const ContactRecord &value);
        esp_err_t set_settings(const NodeSettings &value, int64_t now_us);
        esp_err_t upsert_contact(const ContactRecord &value, int64_t now_us);
        esp_err_t delete_contact(const uint8_t public_key[32], int64_t now_us);
        esp_err_t set_channel(size_t index, const ChannelConfig &value, int64_t now_us);
        esp_err_t delete_channel(size_t index, int64_t now_us);
        // Called after an upstream mutation, under the owner's snapshot mutex.
        void contacts_changed(int64_t now_us);
    private:
        Dataset *dataset_=nullptr;
        NodeSettings settings_{};
        ScopeConfig scope_{};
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
        void update_space();
        size_t find_contact(const uint8_t key[32]) const;
    };
}
