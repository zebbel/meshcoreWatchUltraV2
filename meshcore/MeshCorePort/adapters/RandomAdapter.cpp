#include "RandomAdapter.h"
#include "SHA256.h"
#include "bootloader_random.h"
#include "esp_random.h"
#include <cstring>
#include <algorithm>

namespace meshcore {
    namespace {
        using meshcore_port::crypto::wipe;
        // Output may alias an input: SHA256 finishes through an independent digest.
        void hmac(const uint8_t *key, const uint8_t *value, const uint8_t *suffix,
                  size_t suffix_size, const uint8_t *data, size_t size, uint8_t *out){
            SHA256 sha;
            sha.resetHMAC(key, 32);
            sha.update(value, 32);
            sha.update(suffix, suffix_size);
            sha.update(data, size);
            sha.finalizeHMAC(key, 32, out, 32);
        }
    }
    RandomAdapter::~RandomAdapter(){ wipe(key_, sizeof(key_)); wipe(value_, sizeof(value_)); }
    void RandomAdapter::update(const uint8_t *data, size_t size){
        uint8_t separator = 0;
        hmac(key_, value_, &separator, 1, data, size, key_);
        hmac(key_, value_, nullptr, 0, nullptr, 0, value_);
        if(size){
            separator = 1;
            hmac(key_, value_, &separator, 1, data, size, key_);
            hmac(key_, value_, nullptr, 0, nullptr, 0, value_);
        }
    }
    void RandomAdapter::seed(){
        using meshcore_port::crypto::require;
        require(requests_ == 0, "DRBG already seeded");
        uint8_t entropy[48]{}; // 256-bit entropy + 128-bit nonce
        // The current foundation has no active RF/ADC consumer. Preserve this
        // ordering when the BLE companion is introduced in 4.6.
        bootloader_random_enable();
        esp_fill_random(entropy, sizeof(entropy));
        bootloader_random_disable();
        std::memset(key_, 0, sizeof(key_));
        std::memset(value_, 1, sizeof(value_));
        update(entropy, sizeof(entropy));
        wipe(entropy, sizeof(entropy));
        requests_ = 1;
    }
    void RandomAdapter::random(uint8_t *dest, size_t size){
        using meshcore_port::crypto::require;
        require(requests_ != 0 && (dest || !size), "DRBG not ready/invalid destination");
        // SP800-90A caps generate requests at 2^19 bits. Split larger calls.
        // Fail closed after a conservative 2^32 requests; no weak fallback.
        while(size){
            require(requests_ <= (uint64_t{1} << 32), "DRBG reseed required");
            size_t remaining = std::min(size, size_t{65536});
            size -= remaining;
            while(remaining){
                hmac(key_, value_, nullptr, 0, nullptr, 0, value_);
                const size_t count = std::min(remaining, sizeof(value_));
                std::memcpy(dest, value_, count);
                dest += count;
                remaining -= count;
            }
            update(nullptr, 0);
            ++requests_;
        }
    }
}
