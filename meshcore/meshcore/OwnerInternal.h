#pragma once
#include "MeshCoreTask.h"
#include "MeshCorePowerInternal.h"
#include "CommandQueue.h"
#include "CommandResults.h"
#include "RadioAdapter.h"
#include "RandomAdapter.h"
#include "MeshIdentityStore.h"
#include "MeshCoreStorage.h"
#include "CompanionProtocol.h"
#include "MeshCoreEngine.h"
#include "esp_heap_caps.h"
#include <new>
#include <cstdlib>
#include "CryptoSupport.h"
#include "DevicePreferences.h"
#include "NativeCli.h"
#include "LifecyclePreparation.h"
#include "SettingsPolicy.h"
#include "ResetJournal.h"
#include "ResetIdentity.h"
#include "BluetoothBonds.h"
#include "Bluetooth.h"
#include "AXP2101.h"
#include "SD.h"
#include "esp_system.h"
#include <algorithm>
#include <cstring>
#include "Startup.h"
#include "Scheduler.h"
#include "EventBus.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <limits>

namespace meshcore::owner {
        inline constexpr char tag[]="MeshCore";
        inline constexpr size_t queue_capacity=16;
        static_assert(command_result_capacity>queue_capacity); // queue plus in-flight owner command
        struct Command {
            CommandId id=0; // zero for existing untracked submissions
            RadioOperation operation = RadioOperation::none;
            RadioConfig config{};
            detail::DataCommand data{};
            detail::InboxCommand inbox{};
            detail::TextCommand text{};
            CompanionOperation companion = CompanionOperation::none;
            bool advert=false, flood=false;
        };
        // Derived, non-secret recipient projection. The owner rebuilds it
        // outside the state mutex and publishes one revision atomically.
        struct ChannelIdentitySnapshot {
            uint32_t revision=0;
            bool attempted=false,complete=false;
            ConversationId ids[storage_config::max_channels]{};
        };
        struct Runtime {
            RadioAdapter radio;
            RandomAdapter rng;
            mesh::LocalIdentity identity;
            storage::Store store;
            engine::NativeEngine engine{radio,rng,store};
            CompanionProtocol companion;
            storage::DevicePreferences prefs{};
            uint32_t boot_pin=0;
            char boot_ble_name[storage::ble_name_capacity]{};
            bool lifecycle_pending=false; // written under state lock; owner reads
            bool bond_record_attempted=false;
            uint32_t bond_record_generation=0;
            detail::CommandQueue<Command, queue_capacity> commands;
            ChannelIdentitySnapshot channel_identities{};
            detail::CommandResults command_results{};
        };
        extern RadioStatus radio_snapshot;
        extern IdentityInfo identity_snapshot;
        extern StorageStatus storage_snapshot;
        extern uint32_t data_revision;
        extern uint32_t inbox_operation_revision;
        extern InboxOperation last_inbox_operation;
        extern esp_err_t inbox_operation_result;
        extern uint32_t notified_inbox_revision;
        extern DataOperation last_data_operation;
        extern esp_err_t data_result;
        extern uint32_t operation_revision;
        extern RadioOperation last_operation;
        extern esp_err_t operation_result;
        extern CompanionStatus companion_snapshot;
        extern CompanionPlatform platform;
        extern uint32_t companion_revision;
        extern bool ready_notification_attempted;
        extern CompanionOperation last_companion_operation;
        extern esp_err_t companion_result;
        extern Runtime *runtime;
        extern Status status;
        extern ApplicationEventStatus application_events;
        void take_state();
        void give_state();
        void wake_owner();
        void log_memory(const char *phase);
        void publish_radio_status();
        void copy_storage_status_locked();
        MessageInboxStatus copy_inbox_status_locked();
        void publish_engine_status();
        void publish_dataset_unlock();
        esp_err_t owner_advert(bool flood);
        bool owner_advert_path(const uint8_t *key,AdvertPath &out);
        bool owner_pop_discovery(DiscoveryEvent &out);
        void owner_discard_discovery();
        esp_err_t owner_send_private(const uint8_t *prefix,uint32_t ts,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out);
        esp_err_t owner_send_cli(const uint8_t *prefix,uint8_t type,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out);
        esp_err_t owner_send_channel(size_t index,uint32_t ts,const char *text,size_t len,uint32_t session);
        bool owner_pop_confirmation(MessageConfirmation &out);
        esp_err_t owner_advanced(const uint8_t *data,size_t len,uint32_t session,bool pos,int32_t lat,int32_t lon,AdvancedFrame &out);
        bool owner_pop_advanced(uint32_t session,AdvancedFrame &out);
        void owner_advanced_session(bool ready,uint32_t session);
        bool owner_pop_data_push(uint32_t session,AdvancedFrame &out);
        bool owner_data_stats(CompanionDataStats &out);
        bool owner_next_sync(MessageSyncCandidate &out);
        bool owner_complete_sync(uint64_t id);
        void publish_storage_status();
        void publish_companion_status();
        esp_err_t activate_companion(CompanionOperation op);
        esp_err_t load_dataset();
        esp_err_t dispatch_data(const detail::DataCommand &data);
        esp_err_t owner_settings(const NodeSettings &s);
        esp_err_t owner_upsert(const ContactRecord &c);
        esp_err_t owner_delete(const uint8_t *key);
        esp_err_t owner_channel(size_t i,const ChannelConfig &c);
        esp_err_t owner_scope(const storage::ScopeConfig &scope);
        RadioStatus owner_radio_status();
        esp_err_t owner_delete_channel(size_t i);
        bool owner_sign(const uint8_t *data,size_t len,uint8_t *sig);
        bool owner_export_identity(uint8_t *out);
        uint32_t owner_pin();
        esp_err_t owner_set_pin(uint32_t pin);
        esp_err_t owner_set_tz(int tz);
        bool owner_lifecycle_pending();
        void set_lifecycle(bool pending);
        esp_err_t prepare_lifecycle(bool &was_receiving,bool coordinated=false);
        void remember_current_bond();
        esp_err_t restore_radio(bool was_receiving);
        esp_err_t abandon_lifecycle(bool was_receiving,esp_err_t reason);
        esp_err_t owner_reboot();
        esp_err_t owner_power_off();
        esp_err_t owner_factory_reset();
        esp_err_t regenerate_reset_identity();
        esp_err_t recover_pending_reset();
        esp_err_t owner_import_identity(const uint8_t *key);
        size_t owner_cli(const char *command,char *reply,size_t cap);
        void maybe_publish_ready();
        esp_err_t dispatch_inbox(const detail::InboxCommand &c);
        void publish_inbox_events();
        void publish_application_events();
        void publish_command_completed(CommandId id);
        esp_err_t dispatch(const Command &command,uint64_t &message_id);
        void complete_lifecycle();
        CompanionHost make_host();
}
