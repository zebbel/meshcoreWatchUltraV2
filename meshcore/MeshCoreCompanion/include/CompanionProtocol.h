#pragma once
#include "CompanionPlatform.h"
#include "CompanionStatus.h"
#include "MeshCoreStorage.h"
#include "MeshCoreDiscovery.h"
#include "MeshCoreMessage.h"
#include "BleTransportAdapter.h"
#include "MessageSyncSession.h"
#include "AdvancedCompanion.h"
#include "SigningSession.h"

namespace meshcore {
    struct CompanionHost {
        storage::Store &store;
        const IdentityInfo &identity;
        CompanionPlatform platform;
        esp_err_t (*set_settings)(const NodeSettings &) = nullptr;
        esp_err_t (*upsert_contact)(const ContactRecord &) = nullptr;
        esp_err_t (*delete_contact)(const uint8_t *) = nullptr;
        esp_err_t (*set_channel)(size_t, const ChannelConfig &) = nullptr;
        esp_err_t (*delete_channel)(size_t) = nullptr;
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
        esp_err_t (*advanced_command)(const uint8_t *,size_t,uint32_t,bool,int32_t,int32_t,AdvancedFrame &) = nullptr;
        bool (*pop_advanced)(uint32_t,AdvancedFrame &) = nullptr;
        void (*advanced_session)(bool,uint32_t) = nullptr;
        bool (*pop_data_push)(uint32_t,AdvancedFrame &) = nullptr;
        bool (*data_stats)(CompanionDataStats &) = nullptr;
        esp_err_t (*send_cli)(const uint8_t *,uint8_t,uint8_t,const char *,size_t,uint32_t,MessageSendResult &) = nullptr;
        bool (*sign_data)(const uint8_t *,size_t,uint8_t *) = nullptr;
        bool (*export_identity)(uint8_t *) = nullptr;
        esp_err_t (*import_identity)(const uint8_t *) = nullptr;
        uint32_t (*configured_pin)() = nullptr;
        esp_err_t (*set_pin)(uint32_t) = nullptr;
        size_t (*run_cli)(const char *,char *,size_t) = nullptr;
        esp_err_t (*reboot)() = nullptr;
        bool (*lifecycle_pending)() = nullptr;
        esp_err_t (*factory_reset)() = nullptr;
        bool (*shutdown_draining)() = nullptr;
    };
    class CompanionProtocol {
    public:
        esp_err_t start(const IdentityInfo &identity, BleTransportAdapter::Wake wake,uint32_t pin=0,const char *configured_name="");
        esp_err_t stop();
        bool service(CompanionHost &host, int64_t now);
        void check_advanced_session(CompanionHost &host);
        int64_t deadline_us() const;
        bool response_idle() const {return !output_.length&&!awaiting_submission_;}
        bool shutdown_idle() const {return response_idle()&&!time_pending_&&!contacts_active_;}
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
        companion::SigningSession signing_{};
        companion::WaitingLatch waiting_latch_{};
        bool waiting_response_=false,data_push_output_=false,signing_response_=false;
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
        void handle_identity(CompanionHost &host,int64_t now);
        void handle_contacts(CompanionHost &host);
        void handle_settings(CompanionHost &host,int64_t now);
        void handle_messaging(CompanionHost &host);
        void handle_advanced(CompanionHost &host,int64_t now);
        void next_contact(CompanionHost &host);
        void contact_frame(const ContactRecord &contact);
        bool discovery_frame(CompanionHost &host);
        bool confirmation_frame(CompanionHost &host);
        bool copy_push_frame(const AdvancedFrame &frame);
        bool advanced_frame(CompanionHost &host);
        bool data_push_frame(CompanionHost &host);
        void handle_advanced(CompanionHost &host);
        void code(uint8_t value);
        void error(uint8_t value);
        void result(esp_err_t value);
        void queue_output(int64_t now);
        void drop_data_push();
        bool send_output(CompanionHost &host,int64_t now);
    };
}
