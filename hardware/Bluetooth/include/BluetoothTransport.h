#pragma once
#include "Bluetooth.h"
namespace hardware::bluetooth {
    constexpr size_t max_frame_size = 258;
    constexpr size_t queue_capacity = 12;
    struct Uuids { uint8_t service[16]; uint8_t rx[16]; uint8_t tx[16]; }; // BLE little endian
    struct Frame { uint16_t length = 0; uint8_t data[max_frame_size] = {}; };
    // Callback may run on host or caller task; only signal the consumer's task.
    // Must be nonblocking and must not call Bluetooth APIs. Static lifetime.
    using Wake = void (*)();
    struct TransportConfig { const char *consumer; Uuids uuids; Wake wake = nullptr; };
    struct TransportStatus {
        bool registered = false;
        bool active = false;
        bool ready = false;
        uint32_t session_generation = 0; // changes on queue/session invalidation
        uint16_t mtu = 23;
        size_t rx_pending = 0;
        size_t tx_pending = 0;
        uint32_t tx_failed = 0; // Accepted frames discarded on failure, disconnect, unsubscribe or release.
        uint32_t tx_submitted = 0; // Accepted by stack, not peer acknowledgement.
    };
    // Read GAP and transport generations under one data mutex. Consumers must
    // not combine independently sampled generations for submission accounting.
    // Excludes active pairing PIN and any credential data.
    struct LinkSnapshot {
        State state=State::off;
        uint32_t connection_generation=0;
        bool encrypted=false,authenticated=false;
        TransportStatus transport{};
    };
    esp_err_t register_transport(const TransportConfig &config);
    esp_err_t unregister_transport(const char *consumer); // Off only.
    TransportStatus get_transport_status(const char *consumer);
    LinkSnapshot get_link_snapshot(const char *consumer);
    bool receive(const char *consumer, Frame &frame);
    // Atomically bind frame operations to an authenticated, subscribed session.
    bool receive_for_session(const char *consumer, uint32_t generation, Frame &frame);
    esp_err_t send_for_session(const char *consumer, uint32_t generation, const uint8_t *data, size_t length);
    bool can_send(const char *consumer, size_t length);
    // Nonblocking queue acceptance, not delivery. No silent overwrite.
    esp_err_t send(const char *consumer, const uint8_t *data, size_t length);
}
