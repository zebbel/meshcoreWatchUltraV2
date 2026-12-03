#pragma once
#include "MeshCoreApp.h"
namespace meshcore::detail {
    void init_task(const CompanionPlatform &platform);
    esp_err_t configure_platform(const CompanionPlatform &platform);
    void wake_worker();
    esp_err_t submit_companion(CompanionOperation operation);
    CompanionStatus companion_status();
    Status task_status();
    esp_err_t submit_radio(RadioOperation operation, const RadioConfig &config);
    RadioStatus radio_status();
    esp_err_t submit_advert(bool flood);
    struct DataCommand {
        DataOperation operation = DataOperation::none;
        NodeSettings settings{};
        ContactRecord contact{};
        ChannelConfig channel{};
        size_t index = 0;
    };
    esp_err_t submit_data(const DataCommand &command);
    struct InboxCommand {
        InboxOperation operation=InboxOperation::none;
        uint64_t message_id=0;
        ConversationId conversation{};
        uint32_t seconds=0;
    };
    esp_err_t submit_inbox(const InboxCommand &command,CommandId *out_id=nullptr);
    struct TextCommand {
        ConversationId recipient{};
        size_t length=0; // zero means no text command
        char text[message_text_max+1]{};
    };
    esp_err_t submit_text(const TextCommand &command,CommandId &out_id);
    bool command_result(CommandId id,CommandResult &out);
    MessageInboxStatus inbox_status();
    bool message_snapshot(uint64_t id,MessageInfo &out);
    bool conversation_snapshot(size_t index,uint32_t revision,ConversationInfo &out);
    bool messages_snapshot(const ConversationId &id,uint64_t before,MessageInfo *out,size_t cap,uint32_t revision,size_t &written);
    IdentityInfo identity_info();
    StorageStatus storage_status();
    bool settings_snapshot(NodeSettings &out);
    bool contact_snapshot(size_t index, uint32_t revision, ContactRecord &out);
    bool channel_snapshot(size_t index, uint32_t revision, ChannelInfo &out);
}
