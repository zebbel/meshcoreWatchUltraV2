#include "MeshIdentityStore.h"
#include "NVS.h"
#include "CryptoSupport.h"
#include <cstring>

namespace meshcore::storage {
    namespace {
        using namespace hardware::nvs;
        using meshcore_port::crypto::wipe;
        constexpr size_t identity_size = PRV_KEY_SIZE + PUB_KEY_SIZE;
        static_assert(identity_size == 96);
        constexpr char ns[] = "meshcore", key[] = "identity";
        struct SecretBytes {
            uint8_t bytes[identity_size]{};
            ~SecretBytes(){ wipe(bytes, sizeof(bytes)); }
        };
        esp_err_t decode(SecretBytes &raw, mesh::LocalIdentity &out){
            if(!mesh::LocalIdentity::validatePrivateKey(raw.bytes)) return ESP_ERR_INVALID_RESPONSE;
            // Buffer layout is upstream writeTo: private then public. Re-derive
            // the public half from the private half rather than trusting it.
            mesh::LocalIdentity derived;
            derived.readFrom(raw.bytes, PRV_KEY_SIZE);
            const bool match = std::memcmp(derived.pub_key, raw.bytes + PRV_KEY_SIZE, PUB_KEY_SIZE) == 0;
            if(match) out = derived;
            wipe(&derived, sizeof(derived));
            return match ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
        }
        esp_err_t load(Handle &h, mesh::LocalIdentity &out){
            SecretBytes raw;
            size_t length = 0;
            auto err = read_blob(h, key, nullptr, &length);
            if(err != ESP_OK) return err;
            if(length != identity_size) return ESP_ERR_INVALID_SIZE;
            err = read_blob(h, key, raw.bytes, &length);
            // A disappearing key between the two reads is not a first-use case.
            if(is_not_found(err)) return ESP_ERR_INVALID_STATE;
            if(err != ESP_OK) return err;
            return length == identity_size ? decode(raw, out) : ESP_ERR_INVALID_SIZE;
        }
        esp_err_t create(Handle &h, mesh::LocalIdentity &out, mesh::RNG &rng){
            // Upstream companion rejects 00/FF public-key prefixes. Bounded attempts.
            SecretBytes raw;
            for(unsigned i = 0; i < 32; ++i){
                mesh::LocalIdentity candidate(&rng);
                const bool serialized = candidate.writeTo(raw.bytes, sizeof(raw.bytes)) == sizeof(raw.bytes);
                wipe(&candidate, sizeof(candidate));
                if(!serialized || decode(raw, out) != ESP_OK) continue;
                auto err = write_blob(h, key, raw.bytes, sizeof(raw.bytes));
                if(err == ESP_OK) err = commit(h);
                if(err != ESP_OK){ wipe(&out, sizeof(out)); return err; }
                return ESP_OK;
            }
            return ESP_ERR_INVALID_RESPONSE;
        }
    }
    esp_err_t load_identity(mesh::LocalIdentity &identity){
        hardware::nvs::Handle h;
        auto err = hardware::nvs::open(ns, hardware::nvs::Access::read_only, h);
        if(err == ESP_OK) err = load(h, identity);
        hardware::nvs::close(h);
        return err;
    }
    esp_err_t load_or_create_identity(mesh::LocalIdentity &identity, mesh::RNG &rng, IdentityInfo &info){
        using namespace hardware::nvs;
        info = {};
        Handle h;
        auto err = open(ns, Access::read_write, h);
        if(err == ESP_OK){
            err = load(h, identity);
            if(is_not_found(err)){
                err = create(h, identity, rng);
                info.created_on_boot = err == ESP_OK;
            }
        }
        close(h);
        info.last_error = err;
        if(err == ESP_OK){ info.valid = true; std::memcpy(info.public_key, identity.pub_key, sizeof(info.public_key)); }
        return err;
    }
}
