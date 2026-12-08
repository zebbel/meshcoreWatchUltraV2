#include "EngineInternal.h"
#include <SHA256.h>
namespace meshcore::engine {
    using namespace internal;
    void NativeEngine::channel_id(const mesh::GroupChannel &channel,uint8_t out[32]){
        SHA256 sha;sha.resetHMAC(channel_id_key_,sizeof(channel_id_key_));
        constexpr char domain[]="MeshCore channel conversation v1";
        sha.update(domain,sizeof(domain)-1);sha.update(channel.secret,sizeof(channel.secret));
        sha.finalizeHMAC(channel_id_key_,sizeof(channel_id_key_),out,32);
    }
    bool NativeEngine::channel_conversation(size_t slot,ConversationId &out){
        if(!status_.messaging_ready || !channel_id_key_ready_ || !chat_ ||
            slot>=storage_config::max_channels)return false;
        ChannelDetails channel{};
        const bool ok=chat_->getChannel(int(slot),channel) && channel.name[0];
        if(ok){
            ConversationId id{};id.channel=true;
            channel_id(channel.channel,id.key);
            out=id;
        }
        meshcore_port::crypto::wipe(&channel,sizeof(channel));
        return ok;
    }
    bool NativeEngine::next_companion_message(MessageSyncCandidate &out){
        out={};
        if(!status_.messaging_ready || (!inbox_.status().unsynced_count&&!binary_.size()&&!cli_.size()))return false;
        const auto dataset=store_.status();
        if(!sync_contacts_valid_ || sync_contacts_revision_!=dataset.contact_revision){
            sync_index_.clear_contacts();
            const auto n=contact_count();
            for(size_t i=0;i<n;++i){
                ContactRecord c{};
                if(!read_contact(i,c) || !sync_index_.add_contact(c.public_key)){
                    sync_index_.clear_contacts();break; // fail closed on partial table
                }
            }
            sync_index_.sort_contacts();sync_contacts_revision_=dataset.contact_revision;
            sync_contacts_valid_=true;sync_selection_valid_=false;
        }
        if(!sync_channels_valid_ || sync_channels_revision_!=dataset.channel_revision){
            sync_index_.clear_channels();
            for(size_t i=0;i<storage_config::max_channels;++i){
                ChannelDetails c{};
                if(chat_->getChannel(int(i),c) && c.name[0]){
                    uint8_t id[32];channel_id(c.channel,id);sync_index_.set_channel(i,id);
                }
                meshcore_port::crypto::wipe(&c,sizeof(c));
            }
            sync_channels_revision_=dataset.channel_revision;
            sync_channels_valid_=true;sync_selection_valid_=false;
        }
        if(!sync_selection_valid_ || sync_inbox_revision_!=inbox_.revision()){
            const bool found=inbox_.next_unsynced([this](const MessageInfo &r,uint8_t &slot){return sync_index_.resolve(r,slot);},out);
            sync_selected_id_=found?out.message.id:0;sync_selected_slot_=out.channel_slot;
            sync_inbox_revision_=inbox_.revision();sync_selection_valid_=true;
        }else{
            out.channel_slot=sync_selected_slot_;
            if(sync_selected_id_)inbox_.read(sync_selected_id_,out.message);
        }
        // A new arrival in any repository rearms the waiting latch.
        merge_binary_candidate(binary_,[this](const uint8_t *key,uint8_t &s){return sync_index_.resolve_channel(key,s);},inbox_.latest_received_id(),out);
        return merge_cli_candidate(cli_,[this](const uint8_t *key){return sync_index_.resolve_peer(key);},out);
    }
}
