#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace hardware::sd {
    constexpr const char *mount_point = "/sdcard";
    constexpr size_t max_consumers = 16;
    constexpr size_t max_consumer_name = 31;
    enum class State : uint8_t { off, mounting, mounted, unmounting, fault };
    struct CardInfo { uint64_t capacity_bytes = 0; uint32_t sector_size = 0; uint32_t serial = 0; };

    // Task context only, after foundation initialization. Names are unique,
    // case-sensitive logical component IDs, not task IDs or credentials.
    // Every successful request requires exactly one release. Duplicate calls
    // are errors. No request/release inside a Session. Timeout leaves ownership
    // unchanged; once last-release cleanup starts, the request is consumed even
    // if cleanup fails. A terminal cleanup fault requires reboot.
    esp_err_t request(const char *consumer);
    esp_err_t release(const char *consumer);
    bool has_request(const char *consumer);
    size_t get_consumer_count();
    State get_state(); // Snapshot, does not probe physical card presence.
    bool is_available(); // Probes card detect, latches observed removal.
    esp_err_t is_inserted(bool &inserted);
    esp_err_t get_card_info(CardInfo &info);
    void log_consumers();

    // Exclusive filesystem access; requires explicit existing request.
    // Standard VFS calls only inside a successful session. Close all FILE*/DIR*
    // before close/destruction. Same-task, same-consumer nesting supported.
    // Never call a different SPI peripheral or wait on another task in a session.
    class Session {
    public:
        explicit Session(const char *consumer, uint32_t timeout_ms = 10000);
        ~Session();
        bool ok() const { return locked_; }
        esp_err_t error() const { return error_; }
        void close();
        Session(const Session &) = delete;
        Session &operator=(const Session &) = delete;
    private:
        bool locked_ = false;
        esp_err_t error_ = ESP_ERR_INVALID_STATE;
        void *task_ = nullptr;
    };
}
