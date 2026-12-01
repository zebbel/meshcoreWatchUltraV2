#pragma once
#include "EngineStatus.h"
#include "PacketPool.h"
#include "RadioAdapter.h"
#include "RandomAdapter.h"
#include "MeshCoreStorage.h"
#include <helpers/BaseChatMesh.h>
#include <helpers/SimpleMeshTables.h>

namespace meshcore::engine {
    // Owner-only native integration. This first step is deliberately passive:
    // do not send an ACK for a message that the application cannot yet retain.
    // The existing Store remains authoritative during the feasibility milestone.
    class NativeEngine final {
    public:
        using ReadUtc = esp_err_t (*)(uint32_t &);
        NativeEngine(RadioAdapter &radio, RandomAdapter &rng, storage::Store &store);
        ~NativeEngine();
        NativeEngine(const NativeEngine &) = delete;
        NativeEngine &operator=(const NativeEngine &) = delete;
        void refresh(const mesh::LocalIdentity &identity, ReadUtc read_utc);
        void service(int64_t now_us);
        int64_t deadline_us() const { return next_service_us_; }
        EngineStatus status() const;
        bool initialized() const { return status_.initialized; }
    private:
        class Millis final : public mesh::MillisecondClock {
        public:
            unsigned long getMillis() override;
        };
        class Clock final : public mesh::RTCClock {
        public:
            ReadUtc read = nullptr;
            uint32_t getCurrentTime() override;
            // No contact-driven time adjustment during passive integration.
            // A later feature must route writes through the existing Services bridge.
            void setCurrentTime(uint32_t) override {}
        };
        class RadioView final : public mesh::Radio {
        public:
            RadioView(RadioAdapter &radio, EngineStatus &status): radio_(radio), status_(status) {}
            // The coordinator owns the native radio lifecycle; never start twice.
            void begin() override {}
            int recvRaw(uint8_t *bytes, int size) override;
            uint32_t getEstAirtimeFor(int len) override { return radio_.getEstAirtimeFor(len); }
            float packetScore(float snr, int len) override { return radio_.packetScore(snr, len); }
            bool startSendRaw(const uint8_t *, int) override { ++status_.blocked_tx; return false; }
            bool isSendComplete() override { return false; }
            void onSendFinished() override {} // no TX is started through this view
            void loop() override { radio_.loop(); }
            void setCADEnabled(bool enabled) override { radio_.setCADEnabled(enabled); }
            bool isInRecvMode() const override { return radio_.isInRecvMode(); }
            bool isReceiving() override { return radio_.isReceiving(); }
            float getLastRSSI() const override { return radio_.getLastRSSI(); }
            float getLastSNR() const override;
        private:
            RadioAdapter &radio_;
            EngineStatus &status_;
        };
        class Chat final : public BaseChatMesh {
        public:
            Chat(mesh::Radio &radio, mesh::MillisecondClock &ms, mesh::RNG &rng,
                mesh::RTCClock &clock, PacketPool &pool, SimpleMeshTables &tables,
                storage::Store &store, EngineStatus &status)
                : BaseChatMesh(radio, ms, rng, clock, pool, tables), store_(store), status_(status) {}
        protected:
            mesh::DispatcherAction onRecvPacket(mesh::Packet *packet) override;
            // Passive validation has no forwarding/ACK timing requirements.
            int calcRxDelay(float, uint32_t) const override { return 0; }
            bool getCADEnabled() const override { return store_.settings().cad_enabled; }
            bool allowPacketForward(const mesh::Packet *) override { return false; }
            bool isAutoAddEnabled() const override { return false; }
            void onDiscoveredContact(ContactInfo &, bool, uint8_t, const uint8_t *) override {}
            ContactInfo *processAck(const uint8_t *) override { return nullptr; }
            void onContactPathUpdated(const ContactInfo &) override {}
            void onMessageRecv(const ContactInfo &, mesh::Packet *, uint32_t, const char *) override {}
            void onCommandDataRecv(const ContactInfo &, mesh::Packet *, uint32_t, const char *) override {}
            void onCLICommandRecv(const ContactInfo &, mesh::Packet *, uint32_t, const char *, char *reply) override { if(reply) *reply = 0; }
            void onSignedMessageRecv(const ContactInfo &, mesh::Packet *, uint32_t, const uint8_t *, const char *) override {}
            uint32_t calcFloodTimeoutMillisFor(uint32_t) const override { return 0; }
            uint32_t calcDirectTimeoutMillisFor(uint32_t, uint8_t) const override { return 0; }
            void onSendTimeout() override {}
            void onChannelMessageRecv(const mesh::GroupChannel &, mesh::Packet *, uint32_t, const char *) override {}
            uint8_t onContactRequest(const ContactInfo &, uint32_t, const uint8_t *, uint8_t, uint8_t *) override { return 0; }
            void onContactResponse(const ContactInfo &, const uint8_t *, uint8_t) override {}
        private:
            storage::Store &store_;
            EngineStatus &status_;
        };
        RadioAdapter &radio_;
        RandomAdapter &rng_;
        storage::Store &store_;
        EngineStatus status_{};
        RadioView radio_view_;
        Millis millis_{};
        Clock clock_{};
        PacketPool pool_{};
        SimpleMeshTables tables_{};
        alignas(Chat) unsigned char chat_memory_[sizeof(Chat)]{};
        Chat *chat_ = nullptr;
        bool attempted_ = false;
        uint32_t contact_revision_ = 0, channel_revision_ = 0;
        int64_t next_service_us_ = -1;
        void destroy_chat();
        esp_err_t project_dataset(const mesh::LocalIdentity &identity);
    };
}
