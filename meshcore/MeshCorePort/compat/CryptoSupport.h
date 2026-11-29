#pragma once
#include "psa/crypto.h"
#include "esp_log.h"
#include <cstdlib>
#include <cstddef>
#include <cstdint>

namespace meshcore_port::crypto {
    // Upstream Crypto API has no error return. Never emit plausible but incorrect
    // ciphertext/digests on backend failures. Do not log keys or message data.
    [[noreturn]] inline void fail(const char *operation, psa_status_t status){
        ESP_LOGE("MeshCrypto", "%s failed: %ld", operation, static_cast<long>(status));
        std::abort();
    }
    inline void check(psa_status_t status, const char *operation){
        if(status != PSA_SUCCESS) fail(operation, status);
    }
    inline void require(bool valid, const char *operation){
        if(!valid) fail(operation, PSA_ERROR_INVALID_ARGUMENT);
    }
    inline void wipe(void *data, size_t length){
        auto *p = static_cast<volatile uint8_t *>(data);
        while(length--) *p++ = 0;
    }
}
