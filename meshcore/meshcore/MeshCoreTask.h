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
    // Internal value-copy mailbox. No pointers to caller data.
    struct DataCommand {
        DataOperation operation = DataOperation::none;
        NodeSettings settings{};
        ContactRecord contact{};
        ChannelConfig channel{};
        size_t index = 0;
    };
    esp_err_t submit_data(const DataCommand &command);
    IdentityInfo identity_info();
    StorageStatus storage_status();
    bool settings_snapshot(NodeSettings &out);
    bool contact_snapshot(size_t index, uint32_t revision, ContactRecord &out);
    bool channel_snapshot(size_t index, uint32_t revision, ChannelInfo &out);
}
