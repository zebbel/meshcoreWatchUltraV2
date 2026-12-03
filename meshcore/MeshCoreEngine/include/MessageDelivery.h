#pragma once
#include "MessageInbox.h"
#include <algorithm>
#include <cstring>
#include <limits>

namespace meshcore::engine {
    // All operations are owner-context. Only the TX binding holds a pool packet
    // pointer, until Dispatcher calls logTx/logTxFail before freeing that slot.
    // ACK entries keep full keys + stable IDs, never a contact or inbox pointer.
    class MessageTracker {
    public:
        static constexpr size_t ack_capacity=64, tx_capacity=32, confirmation_capacity=64;
        struct Pending {
            uint64_t id=0, attempt=0;
            uint32_t token=0, timeout_ms=0, session=0;
            bool watch_originated=false;
            uint8_t peer[32]{};
            int64_t queued_us=0, deadline_us=-1;
        };
        struct TxBinding {const void *packet=nullptr;uint64_t id=0,attempt=0;bool direct=false;};
        bool can_queue(bool direct) const {
            bool tx=false,ack=!direct;
            for(const auto &b:tx_)if(!b.packet){tx=true;break;}
            for(const auto &p:pending_)if(!p.id){ack=true;break;}
            return tx&&ack;
        }
        bool token_conflict(uint32_t token,uint64_t same_message) const {
            for(const auto &p:pending_)if(p.id && p.token==token && p.id!=same_message)return true;
            return false;
        }
        bool queued(MessageRecord &r,const void *packet,bool direct,uint32_t token,uint32_t timeout,uint32_t session,int64_t now){
            if(!packet || !r.id || !can_queue(direct))return false;
            for(const auto &b:tx_)if(b.packet==packet)return false;
            const uint64_t attempt=++next_attempt_;
            r.latest_attempt=attempt;if(r.delivery!=MessageDelivery::acknowledged)r.delivery=MessageDelivery::queued;
            for(auto &b:tx_)if(!b.packet){b={packet,r.id,attempt,direct};break;}
            if(direct)for(auto &p:pending_)if(!p.id){
                p.id=r.id;p.attempt=attempt;p.token=token;p.timeout_ms=timeout;p.session=session;p.watch_originated=r.watch_originated;
                std::memcpy(p.peer,r.conversation,32);p.queued_us=now;p.deadline_us=-1;break;
            }
            return true;
        }
        bool terminal(const void *packet,bool success,int64_t now,MessageInbox &inbox){
            if(!packet)return false;
            for(auto &b:tx_)if(b.packet==packet){
                if(auto *r=inbox.find(b.id);r && r->latest_attempt==b.attempt && r->delivery!=MessageDelivery::acknowledged)
                    {r->delivery=success?MessageDelivery::transmitted:MessageDelivery::failed;inbox.changed();}
                if(b.direct)for(auto &p:pending_)if(p.id && p.attempt==b.attempt){
                    if(success)p.deadline_us=now+int64_t(p.timeout_ms)*1000;
                    else p={};
                    break;
                }
                b={};return true;
            }
            return false;
        }
        bool acknowledge(uint32_t token,const uint8_t *authenticated_peer,int64_t now,MessageInbox &inbox,uint8_t peer[32]){
            Pending *matched=nullptr;
            for(auto &p:pending_)if(p.id && p.token==token && p.deadline_us>=0 && now<p.deadline_us &&
                (!authenticated_peer || !std::memcmp(p.peer,authenticated_peer,32))){
                // Repeated extended attempts can share a token. Match the latest
                // transmitted attempt; the wire protocol cannot distinguish them.
                if(!matched || p.attempt>matched->attempt)matched=&p;
            }
            if(!matched)return false;
            const auto copy=*matched;std::memcpy(peer,copy.peer,32);
            if(auto *r=inbox.find(copy.id);r && r->delivery!=MessageDelivery::acknowledged){r->delivery=MessageDelivery::acknowledged;inbox.changed();}
            const auto ms=std::max<int64_t>(0,(now-copy.queued_us)/1000);
            // Local sends have no BLE command/ACK transaction, even if a phone
            // is connected. Update the shared inbox, not its confirmation FIFO.
            if(!copy.watch_originated){
                if(confirm_count_<confirmation_capacity){
                    confirms_[(confirm_head_+confirm_count_)%confirmation_capacity]={token,uint32_t(std::min<int64_t>(ms,UINT32_MAX)),copy.session};
                    ++confirm_count_;
                }else ++confirmation_dropped_;
            }
            // Only retire matching tokens. Another retry can carry another token
            // expected by the app; it remains independently matchable.
            for(auto &p:pending_)if(p.id==copy.id && p.token==token && p.deadline_us>=0)p={};
            return true;
        }
        unsigned expire(int64_t now,MessageInbox &inbox){
            unsigned expired=0;
            for(auto &p:pending_)if(p.id && p.deadline_us>=0 && now>=p.deadline_us){
                if(auto *r=inbox.find(p.id);r && r->latest_attempt==p.attempt && r->delivery!=MessageDelivery::acknowledged)
                    {r->delivery=MessageDelivery::timed_out;inbox.changed();}
                ++expired;p={};
            }
            return expired;
        }
        int64_t deadline() const {
            int64_t due=-1;
            for(const auto &p:pending_)if(p.id && p.deadline_us>=0 && (due<0 || p.deadline_us<due))due=p.deadline_us;
            return due;
        }
        bool pop_confirmation(MessageConfirmation &out){
            if(!confirm_count_)return false;
            out=confirms_[confirm_head_];confirms_[confirm_head_]={};
            confirm_head_=(confirm_head_+1)%confirmation_capacity;--confirm_count_;return true;
        }
        uint32_t confirmation_dropped() const {return confirmation_dropped_;}
    private:
        Pending pending_[ack_capacity]{};
        TxBinding tx_[tx_capacity]{};
        MessageConfirmation confirms_[confirmation_capacity]{};
        size_t confirm_head_=0,confirm_count_=0;
        uint64_t next_attempt_=0;
        uint32_t confirmation_dropped_=0;
    };
}
