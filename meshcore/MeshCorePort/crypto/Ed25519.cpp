#include "Ed25519.h"
#include "monocypher-ed25519.h"

bool Ed25519::verify(const uint8_t signature[64], const uint8_t public_key[32], const void *message, size_t length){
    if(!signature || !public_key || (!message && length)) return false;
    static const uint8_t empty = 0;
    return crypto_ed25519_check(signature, public_key, message ? static_cast<const uint8_t *>(message) : &empty, length) == 0;
}
