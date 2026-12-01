#pragma once
#include "EngineStatus.h"
#include "PacketPool.h"
#include "AdvertCache.h"
#include "RadioAdapter.h"
#include "RandomAdapter.h"
#include "MeshCoreStorage.h"
#include <helpers/BaseChatMesh.h>
#include <helpers/SimpleMeshTables.h>

namespace meshcore::engine {
    // Single owner, with narrow snapshot locking around native dataset mutations.
    class NativeEngine final : public storage::Dataset {
    public:
        using ReadUtc = esp_err_t (*)(uint32_t &);
        using SnapshotLock = void (*)();
        NativeEngine(RadioAdapter &radio, RandomAdapter &rng, storage::Store &store);
        ~NativeEngine();
        NativeEngine(const NativeEngine &) = delete;
        NativeEngine &operator=(const NativeEngine &) = delete;
        void prepare(const mesh::LocalIdentity &identity, ReadUtc read_utc, SnapshotLock lock, SnapshotLock publish_unlock);
        void activate();
        void service(int64_t now_us);
        esp_err_t advertise(bool flood, bool position_valid, int32_t lat, int32_t lon);
        bool busy() const {return pool_.getFreeCount()!=static_cast<int>(PacketPool::capacity);}
        int64_t deadline_us() const { return next_service_us_; }
        EngineStatus status() const;
        bool initialized() const { return status_.initialized; }
        bool advert_path(const uint8_t key[32],AdvertPath &out) const {return paths_.get(key,out);}
        bool pop_discovery(DiscoveryEvent &out);
        void discard_discovery();
        bool reset_dataset() override;
        size_t contact_count() const override;
        bool read_contact(size_t index,ContactRecord &out) const override;
        bool write_contact(const ContactRecord &value) override;
        bool erase_contact(const uint8_t key[32]) override;
        bool read_channel(size_t index,ChannelConfig &out) const override;
        bool write_channel(size_t index,const ChannelConfig *value) override;
    private:
        class Millis final : public mesh::MillisecondClock {
        public: unsigned long getMillis() override;
        };
        class Clock final : public mesh::RTCClock {
        public:
            ReadUtc read = nullptr;
            uint32_t fixed_time = 0;
            bool use_fixed_time = false; // per RX callback or synchronous TX composition
            uint32_t getCurrentTime() override;
            void setCurrentTime(uint32_t) override {} // remote adverts cannot set local time
        };
        class RadioView final : public mesh::Radio {
        public:
            RadioView(RadioAdapter &radio, EngineStatus &status): radio_(radio), status_(status) {}
            void begin() override {} // lifecycle belongs to owner
            int recvRaw(uint8_t *bytes, int size) override;
            uint32_t getEstAirtimeFor(int len) override { return radio_.getEstAirtimeFor(len); }
            float packetScore(float snr, int len) override { return radio_.packetScore(snr, len); }
            bool startSendRaw(const uint8_t *bytes, int size) override;
            bool isSendComplete() override { return radio_.isSendComplete(); }
            void onSendFinished() override { radio_.onSendFinished(); }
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
                mesh::RTCClock &clock, PacketPool &pool, SimpleMeshTables &tables, NativeEngine &owner)
                : BaseChatMesh(radio, ms, rng, clock, pool, tables), owner_(owner) {}
        protected:
            mesh::DispatcherAction onRecvPacket(mesh::Packet *packet) override;
            void onAdvertRecv(mesh::Packet *,const mesh::Identity &,uint32_t,const uint8_t *,size_t) override;
            // Process adverts immediately: retain associated RX signal metrics;
            // no forwarding or delayed message/ACK processing in this stage.
            int calcRxDelay(float, uint32_t) const override { return 0; }
            float getAirtimeBudgetFactor() const override;
            bool getCADEnabled() const override { return owner_.store_.settings().cad_enabled; }
            bool allowPacketForward(const mesh::Packet *) override { return false; }
            bool isAutoAddEnabled() const override { return !(owner_.store_.settings().manual_add_contacts&1); }
            bool shouldAutoAddContactType(uint8_t type) const override;
            bool shouldOverwriteWhenFull() const override {return owner_.store_.settings().autoadd_config&1;}
            uint8_t getAutoAddMaxHops() const override {return owner_.store_.settings().autoadd_max_hops;}
            void onContactOverwrite(const uint8_t *key) override;
            void onContactsFull() override;
            void onDiscoveredContact(ContactInfo &, bool, uint8_t, const uint8_t *) override;
            void logTx(mesh::Packet *,int) override;
            void logTxFail(mesh::Packet *,int) override;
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
            NativeEngine &owner_;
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
        AdvertCache paths_{};
        static constexpr size_t discovery_capacity=32;
        DiscoveryEvent discoveries_[discovery_capacity]{};
        size_t discovery_head_=0,discovery_size_=0;
        alignas(Chat) unsigned char chat_memory_[sizeof(Chat)]{};
        Chat *chat_ = nullptr;
        const mesh::LocalIdentity *identity_=nullptr;
        SnapshotLock lock_=nullptr,publish_unlock_=nullptr;
        uint32_t last_advert_time_=0;
        int64_t next_service_us_ = -1;
        void destroy_chat();
        void push_discovery(const DiscoveryEvent &event);
        void record_discovery(ContactInfo &contact,bool is_new,uint8_t path_len,const uint8_t *path);
    };
}
