#pragma once
#include "MeshCoreMessage.h"
#include "MeshCoreData.h"
#include <cstring>
#include <limits>

namespace meshcore::engine {
    // Owner mutations and public copies use the same task-context snapshot lock.
    // Fixed PSRAM storage, no allocation or failure on a validated insertion.
    // Intrusive slot indices keep global insertion order and per-conversation
    // order independently. IDs are monotonic within a boot, never slot indices.
    class MessageInbox {
    public:
        static constexpr size_t capacity=1000, page_capacity=message_page_capacity;
        static constexpr uint16_t none=UINT16_MAX;
        MessageRecord *find(uint64_t id){
            const auto i=find_slot(id);return i==none?nullptr:&slots_[i].record;
        }
        MessageRecord *equivalent(const MessageRecord &value){
            const auto c=find_conversation(conversation_id(value));
            if(c==none)return nullptr;
            for(auto i=conversations_[c].latest;i!=none;i=slots_[i].older_in_conversation){
                auto &r=slots_[i].record;
                if(r.kind==value.kind && r.outgoing==value.outgoing && r.watch_originated==value.watch_originated && r.sender_timestamp==value.sender_timestamp &&
                    std::memcmp(r.signed_sender_prefix,value.signed_sender_prefix,sizeof(r.signed_sender_prefix))==0 &&
                    std::strcmp(r.text,value.text)==0)return &r;
            }
            return nullptr;
        }
        MessageRecord &retain(const MessageRecord &value,bool &inserted){
            if(auto *existing=equivalent(value)){inserted=false;return *existing;}
            inserted=true;
            if(count_==capacity){
                if(!slots_[oldest_].record.companion_synced)++unsynced_evictions_;
                ++evictions_;remove(oldest_);
            }
            auto c=find_conversation(conversation_id(value));
            if(c==none){
                for(c=0;conversations_[c].count;++c){}
                conversations_[c].id=conversation_id(value);
                ++conversation_count_;
            }
            uint16_t i=0;while(slots_[i].record.id)++i;
            auto &s=slots_[i];auto &r=s.record;r=value;r.id=++next_id_;
            s.conversation=c;s.older=latest_;s.newer=none;
            if(latest_!=none)slots_[latest_].newer=i;else oldest_=i;
            latest_=i;
            auto &summary=conversations_[c];s.older_in_conversation=summary.latest;s.newer_in_conversation=none;
            if(summary.latest!=none)slots_[summary.latest].newer_in_conversation=i;
            summary.latest=i;++summary.count;++count_;
            if(!r.watch_read){++summary.unread;++unread_;}
            if(!r.companion_synced)++unsynced_;
            else include_deadline(r);
            if(!r.outgoing){
                latest_received_id_=r.id;
                if(new_messages_!=UINT32_MAX)++new_messages_;
                if(notice_count_<notice_capacity){notices_[(notice_head_+notice_count_)%notice_capacity]=r.id;++notice_count_;}
                else ++received_event_drops_;
            }
            changed();return r;
        }
        // Oldest eligible incoming record; never removes or marks it synced.
        template<class Eligible> bool next_unsynced(Eligible eligible,MessageSyncCandidate &out) const {
            out={};out.latest_received_id=latest_received_id_;
            if(!unsynced_)return false;
            for(auto i=oldest_;i!=none;i=slots_[i].newer){
                const auto &r=slots_[i].record;uint8_t channel=0xff;
                if(!r.outgoing && !r.companion_synced && eligible(r,channel)){
                    out.message=r;out.channel_slot=channel;return true;
                }
            }
            return false;
        }
        uint64_t latest_received_id() const {return latest_received_id_;}
        size_t size() const {return count_;}
        uint32_t evictions() const {return evictions_;}
        uint32_t unsynced_evictions() const {return unsynced_evictions_;}
        uint32_t revision() const {return revision_;}
        void changed(){++revision_;}
        MessageInboxStatus status() const {
            MessageInboxStatus s{};s.ready=true;s.revision=revision_;s.count=count_;s.capacity=capacity;
            s.conversation_count=conversation_count_;s.unread_count=unread_;s.unsynced_count=unsynced_;
            s.new_messages=new_messages_;s.evictions=evictions_;s.unsynced_evictions=unsynced_evictions_;s.expired=expired_;
            s.retention_seconds=retention_seconds_;
            s.next_expiry_us=deadline_;
            s.received_event_drops=received_event_drops_;
            s.changed_event_drops=changed_event_drops_;
            return s;
        }
        static ConversationId conversation_id(const MessageInfo &r){
            ConversationId id{};id.channel=r.kind==MessageKind::channel;std::memcpy(id.key,r.conversation,32);return id;
        }
        bool read(uint64_t id,MessageInfo &out) const {
            const auto i=find_slot(id);if(i==none)return false;out=slots_[i].record;return true;
        }
        bool conversation_at(size_t index,uint32_t revision,ConversationInfo &out) const {
            if(revision!=revision_ || index>=conversation_count_)return false;
            // Global latest-to-oldest traversal also defines conversation order:
            // exactly one entry per conversation, its current latest retained message.
            for(auto i=latest_;i!=none;i=slots_[i].older){
                const auto &s=slots_[i];const auto &c=conversations_[s.conversation];
                if(c.latest!=i)continue;
                if(index--!=0)continue;
                const auto &r=s.record;out={};out.id=c.id;out.latest_message_id=r.id;out.latest_utc=r.local_utc;out.latest_us=r.local_us;
                out.message_count=c.count;out.unread_count=c.unread;out.latest_outgoing=r.outgoing;out.latest_delivery=r.delivery;
                std::memcpy(out.name,r.conversation_name,sizeof(out.name));std::memcpy(out.latest_text,r.text,sizeof(out.latest_text));return true;
            }
            return false;
        }
        // Newest first; before_id==0 starts at newest, otherwise strictly older.
        // A missing/evicted cursor remains a valid numeric boundary within a boot.
        bool page(const ConversationId &id,uint64_t before_id,MessageInfo *out,size_t limit,uint32_t revision,size_t &written) const {
            written=0;if(!out || !limit || limit>page_capacity || revision!=revision_)return false;
            const auto c=find_conversation(id);if(c==none)return true;
            for(auto i=conversations_[c].latest;i!=none && written<limit;i=slots_[i].older_in_conversation){
                const auto &r=slots_[i].record;if(!before_id || r.id<before_id)out[written++]=r;
            }
            return true;
        }
        bool mark_read(uint64_t id){
            const auto i=find_slot(id);if(i==none)return false;
            if(mark_slot_read(i))changed();
            return true;
        }
        bool mark_conversation_read(const ConversationId &id){
            const auto c=find_conversation(id);if(c==none)return false;
            bool any=false;for(auto i=conversations_[c].latest;i!=none;i=slots_[i].older_in_conversation)any=mark_slot_read(i)||any;
            if(any)changed();
            return true;
        }
        void reset_new_counter(){if(new_messages_){new_messages_=0;changed();}}
        // Internal owner operation for 4.6.5; never exposed as a UI read action.
        bool mark_synced(uint64_t id){
            auto *r=find(id);if(!r)return false;
            if(!r->companion_synced){r->companion_synced=true;--unsynced_;include_deadline(*r);changed();}return true;
        }
        bool set_retention(uint32_t seconds){
            if(!seconds || seconds>max_message_retention_seconds)return false;
            if(retention_seconds_!=seconds){retention_seconds_=seconds;recalculate_deadline();changed();}return true;
        }
        int64_t deadline() const {return deadline_;}
        size_t expire(int64_t now){
            if(deadline_<0 || now<deadline_)return 0;
            size_t n=0;
            for(auto i=oldest_;i!=none;){
                const auto next=slots_[i].newer;const auto &r=slots_[i].record;
                if(r.companion_synced && expiry(r)<=now){remove(i,false);++n;}
                i=next;
            }
            expired_+=static_cast<uint32_t>(n);recalculate_deadline();if(n)changed();return n;
        }
        bool pop_received_notice(uint64_t &id){
            if(!notice_count_)return false;
            id=notices_[notice_head_];notice_head_=(notice_head_+1)%notice_capacity;--notice_count_;return true;
        }
        void received_event_dropped(){++received_event_drops_;}
        void changed_event_dropped(){++changed_event_drops_;}
    private:
        struct Slot {MessageRecord record{};uint16_t older=none,newer=none,older_in_conversation=none,newer_in_conversation=none,conversation=none;};
        struct Conversation {ConversationId id{};uint16_t latest=none,count=0,unread=0;};
        Slot slots_[capacity]{};
        Conversation conversations_[capacity]{};
        uint16_t oldest_=none,latest_=none;
        size_t count_=0,conversation_count_=0,unread_=0,unsynced_=0;
        uint64_t next_id_=0,latest_received_id_=0;
        uint32_t evictions_=0,unsynced_evictions_=0,expired_=0,revision_=0,new_messages_=0;
        uint32_t retention_seconds_=default_message_retention_seconds;
        int64_t deadline_=-1;
        static constexpr size_t notice_capacity=16;
        uint64_t notices_[notice_capacity]{};
        size_t notice_head_=0,notice_count_=0;
        uint32_t received_event_drops_=0,changed_event_drops_=0;
        uint16_t find_slot(uint64_t id) const {
            if(!id)return none;
            for(auto i=latest_;i!=none;i=slots_[i].older){const auto r=slots_[i].record.id;if(r==id)return i;if(r<id)break;}return none;
        }
        uint16_t find_conversation(const ConversationId &id) const {
            for(uint16_t c=0;c<capacity;++c){const auto &v=conversations_[c];if(v.count && v.id.channel==id.channel && !std::memcmp(v.id.key,id.key,32))return c;}return none;
        }
        bool mark_slot_read(uint16_t i){
            auto &s=slots_[i];if(s.record.watch_read)return false;s.record.watch_read=true;--unread_;--conversations_[s.conversation].unread;return true;
        }
        int64_t expiry(const MessageInfo &r) const {
            const auto interval=int64_t(retention_seconds_)*1000000;
            return r.local_us>std::numeric_limits<int64_t>::max()-interval?std::numeric_limits<int64_t>::max():r.local_us+interval;
        }
        void include_deadline(const MessageInfo &r){const auto d=expiry(r);if(deadline_<0 || d<deadline_)deadline_=d;}
        void recalculate_deadline() {
            deadline_=-1;
            for(auto i=oldest_;i!=none;i=slots_[i].newer)if(slots_[i].record.companion_synced)include_deadline(slots_[i].record);
        }
        void remove(uint16_t i,bool update_deadline=true){
            auto &s=slots_[i];auto &c=conversations_[s.conversation];
            const bool earliest=s.record.companion_synced && expiry(s.record)==deadline_;
            if(s.older!=none)slots_[s.older].newer=s.newer;else oldest_=s.newer;
            if(s.newer!=none)slots_[s.newer].older=s.older;else latest_=s.older;
            if(s.older_in_conversation!=none)slots_[s.older_in_conversation].newer_in_conversation=s.newer_in_conversation;
            if(s.newer_in_conversation!=none)slots_[s.newer_in_conversation].older_in_conversation=s.older_in_conversation;else c.latest=s.older_in_conversation;
            if(!s.record.watch_read){--unread_;--c.unread;}
            if(!s.record.companion_synced)--unsynced_;
            if(--c.count==0){c={};--conversation_count_;}
            s={};--count_;if(update_deadline && earliest)recalculate_deadline();
        }
    };
}
