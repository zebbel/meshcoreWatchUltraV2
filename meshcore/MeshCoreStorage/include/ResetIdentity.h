#pragma once
#include <Identity.h>
#include "esp_err.h"
#include "CryptoSupport.h"
#include <cstring>
namespace meshcore::storage {
// No active identity is modified. Commit callback must synchronously validate
// and persist the key. Production uses save_imported_identity, test uses RAM.
// A previous public key, when available, excludes an accidental repeat.
template<class Commit>
esp_err_t generate_reset_identity(mesh::RNG &rng,const uint8_t *previous_public_key,Commit commit){
    struct Secret {
        mesh::LocalIdentity identity;uint8_t key[64]{};
        explicit Secret(mesh::RNG &r):identity(&r){}
        ~Secret(){meshcore_port::crypto::wipe(&identity,sizeof(identity));meshcore_port::crypto::wipe(key,sizeof(key));}
    };
    for(unsigned i=0;i<32;++i){
        Secret candidate(rng);
        if(previous_public_key&&!std::memcmp(candidate.identity.pub_key,previous_public_key,32))continue;
        if(candidate.identity.writeTo(candidate.key,sizeof(candidate.key))!=sizeof(candidate.key)||!mesh::LocalIdentity::validatePrivateKey(candidate.key))continue;
        return commit(candidate.key);
    }
    return ESP_ERR_INVALID_RESPONSE;
}
}
