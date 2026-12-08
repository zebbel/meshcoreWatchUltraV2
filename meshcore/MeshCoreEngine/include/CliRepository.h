#pragma once
#include "MeshCoreMessage.h"
#include "NativeWire.h"
#include "RepositorySlots.h"
#include <cstring>
namespace meshcore::engine {
    inline bool cli_type(uint8_t type){return type==1||type==3;}
    inline bool cli_path(uint8_t len){return native_wire::valid_stored_path(len);}
    inline bool valid_cli_record(const CliRecord &r){
        return cli_type(r.type)&&cli_path(r.path_len)&&r.length&&r.length<=cli_record_text_limit(r.type)&&
            !std::memchr(r.text,0,r.length)&&r.text[r.length]==0;
    }
    class CliRepository {
    public:
        static constexpr size_t capacity=32;
        bool retain(const CliRecord &value){
            if(!valid_cli_record(value)||sequence_==cli_id_mask-1)return false;
            auto &slot=retain_slot(records_,count_,evictions_);
            slot=value;slot.id=cli_id_mask|++sequence_;return true;
        }
        template<class Resolve> bool next(Resolve resolve,CliRecord &out)const{
            out={};for(const auto &r:records_)if(r.id&&(!out.id||r.id<out.id)&&resolve(r.peer))out=r;
            return out.id!=0;
        }
        bool complete(uint64_t id){
            if((id&(cli_id_mask|binary_id_mask))!=cli_id_mask)return false;
            return complete_slot(records_,count_,id);
        }
        size_t size()const{return count_;}uint64_t sequence()const{return sequence_;}uint32_t evictions()const{return evictions_;}
    private:
        CliRecord records_[capacity]{};size_t count_=0;uint64_t sequence_=0;uint32_t evictions_=0;
    };
    // Reception snapshots order independent namespaces even when clock ticks
    // coincide. Binary sequence includes evicted/synchronized arrivals.
    inline bool cli_precedes(const CliRecord &r,const MessageSyncCandidate &out){
        if(!r.id)return false;
        if(out.binary.id)return (out.binary.id&~binary_id_mask)>r.binary_before_sequence;
        return !out.message.id||out.message.id>r.text_before_id;
    }
    template<class Resolve> bool merge_cli_candidate(const CliRepository &repo,Resolve resolve,MessageSyncCandidate &out){
        CliRecord r{};if(repo.next(resolve,r)&&cli_precedes(r,out)){
            out.message={};out.binary={};out.channel_slot=0xff;out.cli=r;
        }
        out.latest_received_id+=repo.sequence();return out.message.id||out.binary.id||out.cli.id;
    }
}
