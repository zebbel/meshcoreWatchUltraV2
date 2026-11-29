#pragma once
#include "CryptoSupport.h"
#include <cstring>

// Only the SHA256/HMAC operations used by upstream; truncation occurs after
// calculating the complete digest, as required by the MeshCore wire format.
class SHA256 {
public:
    SHA256(){
        using namespace meshcore_port::crypto;
        check(psa_crypto_init(), "PSA init");
        check(psa_hash_setup(&hash_, PSA_ALG_SHA_256), "SHA setup");
    }
    ~SHA256(){ clear(); }
    SHA256(const SHA256 &) = delete;
    SHA256 &operator=(const SHA256 &) = delete;

    void resetHMAC(const uint8_t *key, size_t length){
        using namespace meshcore_port::crypto;
        require(key && length, "HMAC key");
        clear();
        psa_key_attributes_t attrs = PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_type(&attrs, PSA_KEY_TYPE_HMAC);
        psa_set_key_bits(&attrs, length * 8);
        psa_set_key_usage_flags(&attrs, PSA_KEY_USAGE_SIGN_MESSAGE);
        psa_set_key_algorithm(&attrs, PSA_ALG_HMAC(PSA_ALG_SHA_256));
        const auto result = psa_import_key(&attrs, key, length, &mac_key_);
        psa_reset_key_attributes(&attrs);
        check(result, "HMAC key import");
        check(psa_mac_sign_setup(&mac_, mac_key_, PSA_ALG_HMAC(PSA_ALG_SHA_256)), "HMAC setup");
        mode_ = Mode::mac;
    }
    void update(const void *data, size_t length){
        using namespace meshcore_port::crypto;
        require(mode_ != Mode::finished && (data || !length), "SHA update arguments");
        if(!length) return;
        const auto *bytes = static_cast<const uint8_t *>(data);
        check(mode_ == Mode::mac ? psa_mac_update(&mac_, bytes, length) : psa_hash_update(&hash_, bytes, length), "SHA/HMAC update");
    }
    void finalize(uint8_t *output, size_t length){ finish(output, length, Mode::hash); }
    void finalizeHMAC(const uint8_t *key, size_t key_length, uint8_t *output, size_t length){
        // Upstream passes the same key as resetHMAC; PSA has retained that key.
        (void)key; (void)key_length;
        finish(output, length, Mode::mac);
    }
private:
    enum class Mode { hash, mac, finished };
    Mode mode_ = Mode::hash;
    psa_hash_operation_t hash_ = PSA_HASH_OPERATION_INIT;
    psa_mac_operation_t mac_ = PSA_MAC_OPERATION_INIT;
    psa_key_id_t mac_key_ = 0;
    void clear(){
        using namespace meshcore_port::crypto;
        check(psa_hash_abort(&hash_), "SHA abort");
        check(psa_mac_abort(&mac_), "HMAC abort");
        if(mac_key_){ check(psa_destroy_key(mac_key_), "HMAC key destroy"); mac_key_ = 0; }
        mode_ = Mode::finished;
    }
    void finish(uint8_t *output, size_t length, Mode expected){
        using namespace meshcore_port::crypto;
        require(mode_ == expected && length <= 32 && (output || !length), "SHA/HMAC finish arguments");
        uint8_t digest[32]{};
        size_t produced = 0;
        check(expected == Mode::mac ? psa_mac_sign_finish(&mac_, digest, sizeof(digest), &produced)
                                    : psa_hash_finish(&hash_, digest, sizeof(digest), &produced), "SHA/HMAC finish");
        require(produced == sizeof(digest), "SHA/HMAC result size");
        if(length) std::memcpy(output, digest, length);
        wipe(digest, sizeof(digest));
        clear();
    }
};
