#pragma once
#include "MeshCoreApp.h"

namespace meshcore::detail {
    // Owner admission and completion ledger, in PSRAM Runtime. All methods
    // require the existing state mutex; never wait, allocate, or signal here.
    class CommandResults {
        CommandResult entries_[command_result_capacity]{};
        CommandId last_id_=0;
    public:
        template<class Queue,class Command>
        esp_err_t enqueue(Queue &queue,Command &command,CommandId *out_id){
            command.id=0;
            if(!out_id)return queue.push(command)?ESP_OK:ESP_ERR_NO_MEM;
            *out_id=0;
            if(last_id_==UINT64_MAX)return ESP_ERR_INVALID_STATE; // never reuse an ID
            CommandResult *slot=nullptr;
            for(auto &entry:entries_){
                if(!entry.id){slot=&entry;break;}
                if(entry.state!=CommandState::pending && (!slot || entry.id<slot->id))slot=&entry;
            }
            if(!slot)return ESP_ERR_NO_MEM;
            command.id=last_id_+1;
            // Commit the reservation only after the actual FIFO accepts it.
            if(!queue.push(command)){command.id=0;return ESP_ERR_NO_MEM;}
            *slot={};slot->id=command.id;last_id_=command.id;*out_id=last_id_;
            return ESP_OK;
        }
        bool complete(CommandId id,esp_err_t result,uint64_t message_id=0){
            if(!id)return false;
            for(auto &entry:entries_)if(entry.id==id){
                if(entry.state!=CommandState::pending)return false;
                entry.result=result;
                entry.message_id=result==ESP_OK?message_id:0;
                entry.state=result==ESP_OK?CommandState::succeeded:CommandState::failed;
                return true;
            }
            return false;
        }
        bool get(CommandId id,CommandResult &out)const{
            if(!id)return false;
            for(const auto &entry:entries_)if(entry.id==id){out=entry;return true;}
            return false;
        }
    };
}
