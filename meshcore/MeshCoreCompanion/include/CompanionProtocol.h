#pragma once
#include "CompanionPlatform.h"
#include "CompanionStatus.h"
#include "MeshCoreStorage.h"
#include "MeshCoreDiscovery.h"
#include "MeshCoreMessage.h"
#include "BleTransportAdapter.h"
#include "MessageSyncSession.h"

namespace meshcore {
    struct CompanionHost {
        storage::Store &store;
        const IdentityInfo &identity;
        CompanionPlatform platform;
        esp_err_t (*set_settings)(const NodeSettings &);
        esp_err_t (*upsert_contact)(const ContactRecord &);
        esp_err_t (*delete_contact)(const uint8_t *);
        esp_err_t (*set_channel)(size_t, const ChannelConfig &);
        esp_err_t (*delete_channel)(size_t);
        esp_err_t (*set_scope)(const storage::ScopeConfig &) = nullptr;
        RadioStatus (*radio_status)() = nullptr;
        esp_err_t (*advertise)(bool flood) = nullptr;
        bool (*advert_path)(const uint8_t *,AdvertPath &) = nullptr;
        bool (*pop_discovery)(DiscoveryEvent &) = nullptr;
        void (*discard_discovery)() = nullptr;
        esp_err_t (*send_private)(const uint8_t *,uint32_t,uint8_t,const char *,size_t,uint32_t,MessageSendResult &) = nullptr;
        esp_err_t (*send_channel)(size_t,uint32_t,const char *,size_t,uint32_t) = nullptr;
        bool (*pop_confirmation)(MessageConfirmation &) = nullptr;
        bool (*next_sync_message)(MessageSyncCandidate &) = nullptr;
        bool (*complete_sync_message)(uint64_t) = nullptr;
    };
    class CompanionProtocol {
    public:
        esp_err_t start(const IdentityInfo &identity, BleTransportAdapter::Wake wake);
        esp_err_t stop();
        bool service(CompanionHost &host, int64_t now);
        int64_t deadline_us() const;
        CompanionStatus status() const { auto copy=status_;copy.protocol_blocked=blocked_session_;return copy; }
    private:
        using Frame = BleTransportAdapter::Frame;
        BleTransportAdapter transport_{};
        CompanionStatus status_{};
        bool have_session_ = false;
        Frame input_{}, output_{};
        uint32_t session_ = 0;
        int64_t output_due_ = -1, time_due_ = -1, submission_due_ = -1;
        bool awaiting_submission_ = false, blocked_session_ = false;
        // One response in flight; commit stable ID only after same-session
        // host submission. Disconnect/reset cancels without mutation.
        companion::SyncTransfer sync_transfer_{};
        companion::WaitingLatch waiting_latch_{};
        bool waiting_response_=false;
        void abandon_sync(){if(sync_transfer_.cancel())++status_.sync_aborted;}
        uint8_t app_target_version_=0;
        bool app_started_=false,app_start_response_=false;
        bool waiting_frame(CompanionHost &host);
        void sync_frame(CompanionHost &host);
        uint32_t submitted_before_ = 0, failed_before_ = 0;
        bool time_pending_ = false, push_output_=false;
        uint32_t time_ticket_ = 0;
        bool contacts_active_ = false;
        size_t contact_index_ = 0, contact_count_ = 0;
        uint32_t contact_revision_ = 0, since_ = 0, most_recent_ = 0;
        void refresh();
        void reset_session();
        void handle(CompanionHost &host, int64_t now);
        void next_contact(CompanionHost &host);
        void contact_frame(const ContactRecord &contact);
        bool discovery_frame(CompanionHost &host);
        bool confirmation_frame(CompanionHost &host);
        void code(uint8_t value);
        void error(uint8_t value);
        void result(esp_err_t value);
        void queue_output(int64_t now);
        bool send_output(CompanionHost &host,int64_t now);
    };
}
