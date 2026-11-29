#include "AES.h"
#include "SHA256.h"
#include "Identity.h"
#include "Packet.h"
#include "helpers/StaticPoolPacketManager.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include <cstring>

namespace hardware::verification {
namespace {
    constexpr const char *tag = "MESH_TEST";
    unsigned passed = 0, failed = 0;
    void check(const char *name, bool ok){
        if(ok){ ++passed; ESP_LOGI(tag, "PASS: %s", name); }
        else { ++failed; ESP_LOGE(tag, "FAIL: %s", name); }
    }
    template<size_t N> bool equals_hex(const uint8_t (&data)[N], const char *hex){
        uint8_t expected[N]{};
        return mesh::Utils::fromHex(expected, sizeof(expected), hex) && std::memcmp(data, expected, N) == 0;
    }
    // Only public RFC 8032 test seeds; never used as production identities.
    class VectorRng final : public mesh::RNG {
    public:
        explicit VectorRng(const char *seed){
            if(!mesh::Utils::fromHex(seed_, sizeof(seed_), seed)) std::abort();
        }
        void random(uint8_t *dest, size_t size) override {
            if(size != sizeof(seed_)) std::abort();
            std::memcpy(dest, seed_, size);
        }
    private:
        uint8_t seed_[32]{};
    };
    void symmetric(){
        const uint8_t key[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
        const uint8_t plaintext[16] = {0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};
        uint8_t ciphertext[16]{}, restored[16]{};
        AES128 aes;
        aes.setKey(key, sizeof(key));
        aes.encryptBlock(ciphertext, plaintext);
        check("AES-128 FIPS 197 encryption", equals_hex(ciphertext, "69c4e0d86a7b0430d8cdb78070b4c55a"));
        uint8_t expected[16]{};
        mesh::Utils::fromHex(expected, sizeof(expected), "69c4e0d86a7b0430d8cdb78070b4c55a");
        aes.decryptBlock(restored, expected);
        check("AES-128 FIPS 197 decryption", std::memcmp(restored, plaintext, sizeof(plaintext)) == 0);
        uint8_t digest[32]{};
        const uint8_t abc[] = {'a','b','c'};
        mesh::Utils::sha256(digest, sizeof(digest), abc, sizeof(abc));
        check("SHA-256 abc", equals_hex(digest, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        mesh::Utils::sha256(digest, sizeof(digest), abc, 1, abc+1, 2);
        check("SHA-256 two fragments", equals_hex(digest, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        uint8_t hmac_key[20]; std::memset(hmac_key, 0x0b, sizeof(hmac_key));
        SHA256 sha;
        sha.resetHMAC(hmac_key, sizeof(hmac_key));
        sha.update("Hi There", 8);
        sha.finalizeHMAC(hmac_key, sizeof(hmac_key), digest, sizeof(digest));
        check("HMAC-SHA256 RFC 4231", equals_hex(digest, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"));
        // Independent expected bytes: Python cryptography AES ECB + hashlib HMAC.
        uint8_t shared[32]; for(size_t i=0; i<sizeof(shared); ++i) shared[i] = static_cast<uint8_t>(i);
        const uint8_t text[] = "MeshCore test";
        uint8_t wire[18]{}, decoded[16]{};
        const int len = mesh::Utils::encryptThenMAC(shared, wire, text, sizeof(text)-1);
        check("MeshCore expected wire ciphertext/MAC", len == 18 && equals_hex(wire, "2a343f9fdacc014992c595ddd1d6c467ba75"));
        mesh::Utils::fromHex(wire, sizeof(wire), "2a343f9fdacc014992c595ddd1d6c467ba75");
        uint8_t padded[16]{}; std::memcpy(padded, text, sizeof(text)-1);
        check("MeshCore MAC/decrypt expected wire", mesh::Utils::MACThenDecrypt(shared, decoded, wire, sizeof(wire)) == 16 && std::memcmp(decoded, padded, 16) == 0);
        wire[2] ^= 1;
        check("MeshCore tampered ciphertext rejected", mesh::Utils::MACThenDecrypt(shared, decoded, wire, sizeof(wire)) == 0);
    }
    void identities(){
        VectorRng seed_a("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
        VectorRng seed_b("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb");
        mesh::LocalIdentity a(&seed_a), b(&seed_b);
        check("Ed25519 RFC 8032 public key A", equals_hex(a.pub_key, "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"));
        check("Ed25519 RFC 8032 public key B", equals_hex(b.pub_key, "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c"));
        const uint8_t empty = 0;
        uint8_t signature[64]{};
        a.sign(signature, &empty, 0);
        const char *expected = "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
                               "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b";
        check("Ed25519 RFC 8032 signature", equals_hex(signature, expected));
        mesh::Utils::fromHex(signature, sizeof(signature), expected);
        check("Ed25519 independent signature verification", a.verify(signature, &empty, 0));
        signature[0] ^= 1;
        check("Ed25519 modified signature rejected", !a.verify(signature, &empty, 0));
        uint8_t ab[32]{}, ba[32]{};
        a.calcSharedSecret(ab, b);
        b.calcSharedSecret(ba, a);
        // Independent X25519 result from SHA-512-derived RFC 8032 scalars.
        check("Ed25519 shared-secret expected bytes", equals_hex(ab, "5166f24a6918368e2af831a4affadd97af0ac326bdf143596c045967cc00230e"));
        check("Ed25519 shared-secret symmetry", std::memcmp(ab, ba, sizeof(ab)) == 0);
        uint8_t blob[PRV_KEY_SIZE + PUB_KEY_SIZE]{};
        auto size = a.writeTo(blob, sizeof(blob));
        mesh::LocalIdentity restored;
        if(size == sizeof(blob)){
            restored.readFrom(blob, size);
            restored.sign(signature, &empty, 0);
        }
        check("Identity full serialization", size == sizeof(blob) && restored.matches(a) && equals_hex(signature, expected));
        mesh::LocalIdentity private_only;
        if(size == sizeof(blob)) private_only.readFrom(blob, PRV_KEY_SIZE);
        check("Identity private-only public derivation", size == sizeof(blob) && private_only.matches(a));
        meshcore_port::crypto::wipe(blob, sizeof(blob));
    }
    void packets(){
        mesh::Packet packet;
        packet.header = static_cast<uint8_t>((PAYLOAD_TYPE_RAW_CUSTOM << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD);
        packet.setPathHashSizeAndCount(1, 2);
        packet.path[0] = 0xab; packet.path[1] = 0xcd;
        packet.payload_len = 3;
        packet.payload[0] = 1; packet.payload[1] = 2; packet.payload[2] = 3;
        uint8_t wire[MAX_TRANS_UNIT]{};
        const uint8_t expected[] = {0x3d, 0x02, 0xab, 0xcd, 1, 2, 3};
        auto size = packet.writeTo(wire);
        check("Packet expected wire format", size == sizeof(expected) && packet.getRawLength() == static_cast<int>(sizeof(expected)) && std::memcmp(wire, expected, sizeof(expected)) == 0);
        mesh::Packet copy;
        bool read = copy.readFrom(expected, sizeof(expected));
        check("Packet decode expected wire", read && copy.header == packet.header && copy.path_len == 2 && copy.payload_len == 3 && std::memcmp(copy.path, packet.path, 2) == 0 && std::memcmp(copy.payload, packet.payload, 3) == 0);
        uint8_t hash[MAX_HASH_SIZE]{};
        packet.calculatePacketHash(hash);
        check("Packet SHA-256 hash prefix", equals_hex(hash, "79fe4402a97bd68f"));
        check("Packet reserved path size rejected", !mesh::Packet::isValidPathLen(0xc1));
    }
    void pool(){
        // Upstream pool allocates at construction and has no releasing destructor.
        // Keep this small verification pool alive for the lifetime of this test build.
        static StaticPoolPacketManager manager(4);
        mesh::Packet *p[4]{};
        bool all = true;
        for(auto &entry:p){ entry = manager.allocNew(); all = all && entry; }
        check("Packet pool allocation", all && manager.getFreeCount() == 0);
        check("Packet pool exhaustion", manager.allocNew() == nullptr);
        if(!all){ for(auto *entry:p) manager.free(entry); return; }
        manager.queueOutbound(p[0], 5, 100);
        manager.queueOutbound(p[1], 1, 100);
        manager.queueInbound(p[2], 200);
        check("Packet pool future outbound", manager.getNextOutbound(99) == nullptr);
        auto *first = manager.getNextOutbound(100);
        auto *second = manager.getNextOutbound(100);
        check("Packet pool outbound priority", first == p[1] && second == p[0]);
        check("Packet pool future inbound", manager.getNextInbound(199) == nullptr);
        auto *in = manager.getNextInbound(200);
        check("Packet pool inbound deadline", in == p[2]);
        manager.free(first); manager.free(second); manager.free(in); manager.free(p[3]);
        check("Packet pool all returned", manager.getFreeCount() == 4 && manager.getOutboundTotal() == 0);
    }
    void heap(const char *phase){
        ESP_LOGI(tag, "%s internal free=%zu minimum=%zu; PSRAM free=%zu", phase,
            heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
            heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
            heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
}
void loop(){
    static bool finished = false;
    if(finished) return;
    finished = true;
    ESP_LOGI(tag, "MeshCore 4.1 one-shot verification; expected upstream 75b04ef, Monocypher 0d85f98");
    heap("Before");
    symmetric(); identities(); packets(); pool();
    heap("After (verification pool retained)");
    if(failed) ESP_LOGE(tag, "FINISHED: passed=%u failed=%u", passed, failed);
    else ESP_LOGI(tag, "FINISHED: passed=%u failed=0", passed);
}
}
