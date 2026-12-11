#pragma once
#include "EngineStatus.h"
#include "PacketPool.h"
#include "AdvertCache.h"
#include "MessageDelivery.h"
#include "MessageSyncIndex.h"
#include "AdvancedState.h"
#include "ScopeSelection.h"
#include "BinaryRepository.h"
#include "CliRepository.h"
#include "TransientPeer.h"
#include "PacketData.h"
#include "RadioAdapter.h"
#include "RandomAdapter.h"
#include "MeshCoreStorage.h"
#include "TelemetryFrames.h"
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
        using ReadTelemetry=telemetry::Sample (*)(const NodeSettings &,uint8_t);
        void set_telemetry_reader(ReadTelemetry reader){read_telemetry_=reader;}
        esp_err_t advertise(bool flood, bool position_valid, int32_t lat, int32_t lon);
        esp_err_t send_private(const uint8_t prefix[6],uint32_t timestamp,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out);
        esp_err_t send_cli(const uint8_t prefix[6],uint8_t type,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out);
        esp_err_t send_channel(size_t index,uint32_t timestamp,const char *text,size_t len,uint32_t session);
        // Owner-only application path; no BLE session and no prefix routing.
        esp_err_t send_local_text(const ConversationId &recipient,const char *text,size_t len,MessageSendResult &out);
        bool pop_confirmation(MessageConfirmation &out){return tracker_.pop_confirmation(out);}
        // Owner-only projection for application recipient access. The same
        // opaque identity is used by the inbox and companion sync; no PSK leaves
        // the engine. False leaves out unchanged (empty/invalid/unready slot).
        bool channel_conversation(size_t slot,ConversationId &out);
        // Owner-only; no snapshot lock while computing channel IDs/sorting keys.
        bool next_companion_message(MessageSyncCandidate &out);
        bool complete_companion_sync_locked(uint64_t id){
            if(id&binary_id_mask)return binary_.complete(id);
            if(id&cli_id_mask)return cli_.complete(id);
            const auto *r=inbox_.find(id);return r && !r->outgoing && inbox_.mark_synced(id);
        }
        esp_err_t advanced_command(const uint8_t *input,size_t length,uint32_t session,bool position_valid,int32_t lat,int32_t lon,AdvancedFrame &out);
        bool pop_advanced(uint32_t session,AdvancedFrame &out);
        bool pop_data_push(uint32_t session,AdvancedFrame &out){return data_push_.pop(session,out);}
        bool data_stats(CompanionDataStats &out)const;
        void advanced_session(bool ready,uint32_t session);
        bool busy() const {return pool_.getFreeCount()!=static_cast<int>(PacketPool::capacity);}
        int64_t deadline_us() const {
            const auto d=inbox_.deadline();const auto a=advanced_deadline();
            auto next=next_service_us_;if(d>=0&&(next<0||d<next))next=d;if(a>=0&&(next<0||a<next))next=a;return next;
        }
        // Called only by the owner, or for const copies under the state mutex.
        MessageInboxStatus inbox_status() const {return inbox_.status();}
        bool message(uint64_t id,MessageInfo &out) const {return inbox_.read(id,out);}
        bool conversation(size_t index,uint32_t revision,ConversationInfo &out) const {return inbox_.conversation_at(index,revision,out);}
        bool messages(const ConversationId &id,uint64_t before,MessageInfo *out,size_t cap,uint32_t revision,size_t &written) const {return inbox_.page(id,before,out,cap,revision,written);}
        // Owner must hold the snapshot lock for these mutations.
        bool mark_message_read(uint64_t id){return inbox_.mark_read(id);}
        bool mark_conversation_read(const ConversationId &id){return inbox_.mark_conversation_read(id);}
        void reset_new_message_counter(){inbox_.reset_new_counter();}
        bool set_retention_locked(uint32_t seconds){return inbox_.set_retention(seconds);}
        bool pop_received_notice_locked(uint64_t &id){return inbox_.pop_received_notice(id);}
        void received_event_dropped_locked(){inbox_.received_event_dropped();}
        void changed_event_dropped_locked(){inbox_.changed_event_dropped();}
        void set_cli_timezone_quarters(int8_t value){cli_timezone_quarters_=value;} // owner only
        bool storage_safe() const {return !busy() && tracker_.deadline()<0 && !advanced_.active();}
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
        // Owner-only, snapshot lock held, valid local UTC captured before locking.
        size_t prune_expired_repeaters_locked(uint32_t utc,int64_t now_us,size_t &failed);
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
            RadioView(RadioAdapter &radio, EngineStatus &status,DataPushQueue &push): radio_(radio), status_(status),push_(push) {}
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
            DataPushQueue &push_;
        };
        class Chat final : public BaseChatMesh {
        public:
            Chat(mesh::Radio &radio, mesh::MillisecondClock &ms, mesh::RNG &rng,
                mesh::RTCClock &clock, PacketPool &pool, SimpleMeshTables &tables, NativeEngine &owner)
                : BaseChatMesh(radio, ms, rng, clock, pool, tables), owner_(owner) {}
            uint16_t error_flags()const{return _err_flags;}
        protected:
            void onRawDataRecv(mesh::Packet *) override;
            void onControlDataRecv(mesh::Packet *) override;
            void onChannelDataRecv(const mesh::GroupChannel &,mesh::Packet *,uint16_t,const uint8_t *,size_t) override;
            mesh::DispatcherAction onRecvPacket(mesh::Packet *packet) override;
            void onAdvertRecv(mesh::Packet *,const mesh::Identity &,uint32_t,const uint8_t *,size_t) override;
            // Dispatcher delay retains per-packet signal metadata in the pool.
            void logRx(mesh::Packet *,int,float) override;
            int calcRxDelay(float score,uint32_t airtime) const override;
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
            int searchPeersByHash(const uint8_t *) override;
            void getPeerSharedSecret(uint8_t *,int) override;
            void onPeerDataRecv(mesh::Packet *,uint8_t,int,const uint8_t *,uint8_t *,size_t) override;
            void onGroupDataRecv(mesh::Packet *,uint8_t,const mesh::GroupChannel &,uint8_t *,size_t) override;
            bool onPeerPathRecv(mesh::Packet *,int,const uint8_t *,uint8_t *,uint8_t,uint8_t,uint8_t *,uint8_t) override;
            bool onContactPathRecv(ContactInfo &,uint8_t *,uint8_t,uint8_t *,uint8_t,uint8_t,uint8_t *,uint8_t) override;
            void onAckRecv(mesh::Packet *,uint32_t) override;
            ContactInfo *processAck(const uint8_t *) override;
            void onContactPathUpdated(const ContactInfo &) override;
            void onMessageRecv(const ContactInfo &, mesh::Packet *, uint32_t, const char *) override;
            void onCommandDataRecv(const ContactInfo &, mesh::Packet *, uint32_t, const char *) override;
            void onCLICommandRecv(const ContactInfo &, mesh::Packet *, uint32_t, const char *, char *reply) override;
            void onSignedMessageRecv(const ContactInfo &, mesh::Packet *, uint32_t, const uint8_t *, const char *) override;
            uint32_t calcFloodTimeoutMillisFor(uint32_t ms) const override {return 500+16*ms;}
            uint32_t calcDirectTimeoutMillisFor(uint32_t ms,uint8_t path) const override {return 500+(6*ms+250)*((path&63)+1);}
            uint8_t getExtraAckTransmitCount() const override {return owner_.store_.settings().multi_acks;}
            void sendFloodScoped(const ContactInfo &,mesh::Packet *,uint32_t) override;
            void sendFloodScoped(const mesh::GroupChannel &,mesh::Packet *,uint32_t) override;
            void onSendTimeout() override {}
            void onChannelMessageRecv(const mesh::GroupChannel &, mesh::Packet *, uint32_t, const char *) override;
            uint8_t onContactRequest(const ContactInfo &, uint32_t, const uint8_t *, uint8_t, uint8_t *) override;
            void onContactResponse(const ContactInfo &, const uint8_t *, uint8_t) override;
            void onTraceRecv(mesh::Packet *,uint32_t,uint32_t,uint8_t,const uint8_t *,const uint8_t *,uint8_t) override;
        private:
            NativeEngine &owner_;
            bool peer_valid_[MAX_SEARCH_RESULTS]{};
            uint8_t peer_keys_[MAX_SEARCH_RESULTS][32]{};
            const uint8_t *ack_peer_=nullptr; // synchronous authenticated PATH callback only
            bool valid_peer(int i) const {return i>=0 && i<MAX_SEARCH_RESULTS && peer_valid_[i];}
            bool validate_encrypted_path(mesh::Packet *);
            void begin_contact_mutation(uint32_t actual_utc,const uint8_t *key=nullptr);
            void end_contact_mutation();
        };
        RadioAdapter &radio_;
        RandomAdapter &rng_;
        storage::Store &store_;
        EngineStatus status_{};
        DataPushQueue data_push_{};
        RadioView radio_view_;
        Millis millis_{};
        Clock clock_{};
        PacketPool pool_{};
        SimpleMeshTables tables_{};
        AdvertCache paths_{};
        MessageInbox inbox_{};
        BinaryRepository binary_{};
        CliRepository cli_{};
        TransientPeer transient_{};
        MessageSyncIndex sync_index_{};
        bool sync_contacts_valid_=false,sync_channels_valid_=false,sync_selection_valid_=false;
        uint32_t sync_contacts_revision_=0,sync_channels_revision_=0,sync_inbox_revision_=0;
        uint64_t sync_selected_id_=0;
        uint8_t sync_selected_slot_=0xff;
        MessageTracker tracker_{};
        SignedAdvertCache signed_adverts_{};
        AdvancedPending advanced_{};
        ScopeSelection scope_selection_{};
        AdvancedFrame advanced_result_{};
        uint8_t advanced_result_peer_[32]{};
        bool unique_peer_prefix(const uint8_t *) const;
        AdvancedConnection connections_[16]{};
        int64_t advanced_deadline() const;
        void service_advanced(int64_t now);
        void cancel_advanced();
        void reap_transient();
        bool transient_response_allowed(const uint8_t *key,uint32_t tag,int64_t now) const;
        void record_cli(const ContactInfo &,mesh::Packet *,uint32_t,uint8_t,const char *);
        void cancel_queued(const void *packet);
        void close_connection(AdvancedConnection &c);
        void touch_connection(const uint8_t *,int64_t);
        AdvancedConnection *connection(const uint8_t *);
        void advanced_response(const ContactInfo &,const uint8_t *,size_t);
        esp_err_t import_signed_advert(const uint8_t *,size_t);
        void cache_signed_advert(const mesh::Packet &,const uint8_t *,uint32_t);
        uint8_t channel_id_key_[32]{}; // RAM-only, randomized once after RNG seed
        bool channel_id_key_ready_=false;
        uint32_t received_utc_=0;
        float received_rssi_=0,received_snr_=0;
        int8_t cli_timezone_quarters_=0;
        ReadTelemetry read_telemetry_=nullptr;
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
        esp_err_t send_data(const uint8_t *,size_t);
        void scoped_flood(mesh::Packet *packet,uint32_t delay,bool default_only=false);
        void cancel_new_outbound(int prior_count);
        bool safe_tuning();
        // Set only around synchronous local packet composition; callbacks use
        // the saved default flood scope instead of a phone session override.
        bool local_text_scope_=false;
        esp_err_t send_private_impl(const uint8_t *key,size_t key_len,uint32_t timestamp,uint8_t attempt,const char *text,size_t len,uint32_t session,bool local,MessageSendResult &out);
        esp_err_t send_channel_impl(size_t index,uint32_t timestamp,const char *text,size_t len,uint32_t session,bool local,MessageSendResult *out);
        void channel_id(const mesh::GroupChannel &,uint8_t out[32]);
        void record_receive(const ContactInfo &,mesh::Packet *,uint32_t,const char *,const uint8_t *signed_prefix);
        void record_channel(const mesh::GroupChannel &,mesh::Packet *,uint32_t,const char *);
        void retain_receive(const MessageRecord &);
        void terminal(mesh::Packet *,bool success);
        void expire_messages(int64_t now);
        void set_receive_metadata(MessageRecord &,const mesh::Packet *);
        void push_discovery(const DiscoveryEvent &event);
        void record_discovery(ContactInfo &contact,bool is_new,uint8_t path_len,const uint8_t *path);
    };
}
