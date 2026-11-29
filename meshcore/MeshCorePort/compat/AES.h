#pragma once
#include "CryptoSupport.h"
#include <cstring>

// Native PSA-backed subset of the Arduino Crypto AES128 API used by MeshCore.
class AES128 {
public:
    AES128(){ meshcore_port::crypto::check(psa_crypto_init(), "PSA init"); }
    ~AES128(){ clear(); }
    AES128(const AES128 &) = delete;
    AES128 &operator=(const AES128 &) = delete;

    void setKey(const uint8_t *key, size_t length){
        using namespace meshcore_port::crypto;
        require(key && length == 16, "AES key length");
        clear();
        psa_key_attributes_t attrs = PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_type(&attrs, PSA_KEY_TYPE_AES);
        psa_set_key_bits(&attrs, 128);
        psa_set_key_usage_flags(&attrs, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
        psa_set_key_algorithm(&attrs, PSA_ALG_ECB_NO_PADDING);
        const auto result = psa_import_key(&attrs, key, length, &key_id_);
        psa_reset_key_attributes(&attrs);
        check(result, "AES key import");
    }
    void encryptBlock(uint8_t *dest, const uint8_t *src){ crypt(dest, src, true); }
    void decryptBlock(uint8_t *dest, const uint8_t *src){ crypt(dest, src, false); }
private:
    psa_key_id_t key_id_ = 0;
    void clear(){
        if(key_id_){
            meshcore_port::crypto::check(psa_destroy_key(key_id_), "AES key destroy");
            key_id_ = 0;
        }
    }
    void crypt(uint8_t *dest, const uint8_t *src, bool encrypt){
        using namespace meshcore_port::crypto;
        require(key_id_ && dest && src, "AES block arguments");
        uint8_t out[32]{};
        size_t length = 0;
        auto err = encrypt ? psa_cipher_encrypt(key_id_, PSA_ALG_ECB_NO_PADDING, src, 16, out, sizeof(out), &length)
                           : psa_cipher_decrypt(key_id_, PSA_ALG_ECB_NO_PADDING, src, 16, out, sizeof(out), &length);
        check(err, "AES block");
        require(length == 16, "AES result size");
        std::memcpy(dest, out, 16);
        wipe(out, sizeof(out));
    }
};
