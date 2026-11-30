#pragma once
#include <Utils.h>
#include <stdint.h>

namespace meshcore {
    // Owner task only. Instantiate once before Bluetooth/Wi-Fi or ADC use.
    // HMAC-DRBG (SHA-256, SP800-90A) seeded by the ESP32-S3 true entropy source.
    class RandomAdapter final : public mesh::RNG {
    public:
        RandomAdapter() = default;
        ~RandomAdapter();
        RandomAdapter(const RandomAdapter &) = delete;
        RandomAdapter &operator=(const RandomAdapter &) = delete;
        void seed();
        void random(uint8_t *dest, size_t size) override;
    private:
        uint8_t key_[32]{}, value_[32]{};
        uint64_t requests_ = 0;
        void update(const uint8_t *data, size_t size);
    };
}
