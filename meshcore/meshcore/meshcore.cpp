#include "MeshCoreApp.h"
#include "MeshCoreTask.h"
#include "esp_log.h"
#include "CryptoSupport.h"
#include <cstring>

namespace meshcore {
    void init(const CompanionPlatform &platform){
        detail::init_task(platform);
        ESP_LOGI("meshcore", "Foundation initialized");
    }
    void loop(){}
    Status get_status(){ return detail::task_status(); }
    bool is_ready(){ return get_status().runtime_ready; }
    esp_err_t configure_companion_platform(const CompanionPlatform &platform){return detail::configure_platform(platform);}
    void notify_companion_platform(){ detail::wake_worker(); }
    esp_err_t start_companion(){ return detail::submit_companion(CompanionOperation::start); }
    esp_err_t stop_companion(){ return detail::submit_companion(CompanionOperation::stop); }
    CompanionStatus get_companion_status(){ return detail::companion_status(); }
    esp_err_t configure_radio(const RadioConfig &config){ return detail::submit_radio(RadioOperation::configure, config); }
    esp_err_t start_radio(){ return detail::submit_radio(RadioOperation::start, {}); }
    esp_err_t stop_radio(){ return detail::submit_radio(RadioOperation::stop, {}); }
    esp_err_t restart_radio(){ return detail::submit_radio(RadioOperation::restart, {}); }
    esp_err_t send_advertisement(bool flood){ return detail::submit_advert(flood); }
    RadioStatus get_radio_status(){ return detail::radio_status(); }
    esp_err_t reload_storage(){ detail::DataCommand command{}; command.operation=DataOperation::reload; return detail::submit_data(command); }
    IdentityInfo get_identity(){ return detail::identity_info(); }
    StorageStatus get_storage_status(){ return detail::storage_status(); }
    bool get_settings(NodeSettings &settings){ return detail::settings_snapshot(settings); }
    esp_err_t set_settings(const NodeSettings &settings){ detail::DataCommand command{}; command.operation=DataOperation::settings; command.settings=settings; return detail::submit_data(command); }
    esp_err_t upsert_contact(const ContactRecord &contact){ detail::DataCommand command{}; command.operation=DataOperation::upsert_contact; command.contact=contact; return detail::submit_data(command); }
    esp_err_t delete_contact(const uint8_t public_key[32]){
        if(!public_key) return ESP_ERR_INVALID_ARG;
        detail::DataCommand command{}; command.operation=DataOperation::delete_contact;
        std::memcpy(command.contact.public_key,public_key,32); return detail::submit_data(command);
    }
    esp_err_t set_channel(size_t index,const ChannelConfig &channel){
        detail::DataCommand command{}; command.operation=DataOperation::set_channel; command.index=index; command.channel=channel;
        const auto err=detail::submit_data(command); meshcore_port::crypto::wipe(command.channel.secret,sizeof(command.channel.secret)); return err;
    }
    esp_err_t delete_channel(size_t index){ detail::DataCommand command{}; command.operation=DataOperation::delete_channel; command.index=index; return detail::submit_data(command); }
    bool get_contact(size_t index,uint32_t revision,ContactRecord &contact){ return detail::contact_snapshot(index,revision,contact); }
    bool get_channel(size_t index,uint32_t revision,ChannelInfo &channel){ return detail::channel_snapshot(index,revision,channel); }
    MessageInboxStatus get_inbox_status(){return detail::inbox_status();}
    bool get_message(uint64_t id,MessageInfo &out){return detail::message_snapshot(id,out);}
    bool get_conversation(size_t index,uint32_t revision,ConversationInfo &out){return detail::conversation_snapshot(index,revision,out);}
    bool get_messages(const ConversationId &id,uint64_t before,MessageInfo *out,size_t cap,uint32_t revision,size_t &written){
        return detail::messages_snapshot(id,before,out,cap,revision,written);
    }
    esp_err_t mark_message_read(uint64_t id){
        if(!id)return ESP_ERR_INVALID_ARG;
        detail::InboxCommand c{};c.operation=InboxOperation::mark_message_read;c.message_id=id;return detail::submit_inbox(c);
    }
    esp_err_t mark_conversation_read(const ConversationId &id){
        detail::InboxCommand c{};c.operation=InboxOperation::mark_conversation_read;c.conversation=id;return detail::submit_inbox(c);
    }
    esp_err_t reset_new_message_counter(){detail::InboxCommand c{};c.operation=InboxOperation::reset_new_counter;return detail::submit_inbox(c);}
    esp_err_t set_message_retention(uint32_t seconds){
        if(!seconds || seconds>max_message_retention_seconds)return ESP_ERR_INVALID_ARG;
        detail::InboxCommand c{};c.operation=InboxOperation::set_retention;c.seconds=seconds;return detail::submit_inbox(c);
    }
    bool get_radio_config(RadioConfig &config){
        const auto snapshot = get_radio_status();
        if(!snapshot.configured) return false;
        config = snapshot.applied;
        return true;
    }
}
