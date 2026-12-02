#pragma once
#include "MeshCoreMessage.h"
#include "RepositorySlots.h"
#include <cstring>
namespace meshcore::engine {
    // Owner-only, fixed PSRAM allocation. No pointers leave this class.
    class BinaryRepository {
    public:
        static constexpr size_t capacity=64;
        bool retain(const BinaryRecord &value){
            if(value.length>binary_payload_max || sequence_==cli_id_mask-1)return false;
            auto &slot=retain_slot(records_,count_,evictions_);
            slot=value;slot.id=binary_id_mask|++sequence_;return true;
        }
        template<class Resolve> bool next(Resolve resolve,BinaryRecord &out,uint8_t &slot)const{
            out={};slot=0xff;
            for(const auto &r:records_){uint8_t current=0xff;
                if(r.id&&(!out.id||r.id<out.id)&&resolve(r.channel,current)){out=r;slot=current;}
            }
            return out.id!=0;
        }
        bool complete(uint64_t id){
            if((id&(binary_id_mask|cli_id_mask))!=binary_id_mask)return false;
            return complete_slot(records_,count_,id);
        }
        size_t size()const{return count_;}
        uint64_t sequence()const{return sequence_;}
        uint32_t evictions()const{return evictions_;}
    private:
        BinaryRecord records_[capacity]{};
        size_t count_=0;uint64_t sequence_=0;uint32_t evictions_=0;
    };
    // Snapshot of the newest preceding text reception fixes ordering even if
    // two callbacks have the same monotonic timestamp; no extra per-text RAM.
    inline bool binary_precedes(const BinaryRecord &r,uint64_t text_id){return r.id&&(!text_id||text_id>r.text_before_id);}
    template<class Resolve> bool merge_binary_candidate(const BinaryRepository &repo,Resolve resolve,uint64_t text_latest,MessageSyncCandidate &out){
        BinaryRecord r{};uint8_t slot=0xff;
        if(repo.next(resolve,r,slot)&&binary_precedes(r,out.message.id)){
            out.message={};out.binary=r;out.channel_slot=slot;
        }
        out.latest_received_id=text_latest+repo.sequence();
        return out.message.id||out.binary.id;
    }
}
