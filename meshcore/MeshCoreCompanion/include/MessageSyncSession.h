#pragma once
#include <stdint.h>

namespace meshcore::companion {
    // One stable ID, no retained pointer. Queue acceptance is not submission.
    // Session invalidation is deliberately conservative, even if a notification
    // may already have reached the phone before a disconnect was observed.
    class SyncTransfer {
        uint64_t id_=0;
        uint32_t session_=0,submitted_=0,failed_=0;
        bool queued_=false;
    public:
        uint64_t id() const {return id_;}
        void prepare(uint64_t id,uint32_t session){id_=id;session_=session;queued_=false;}
        void queued(uint32_t submitted,uint32_t failed){
            if(id_){submitted_=submitted;failed_=failed;queued_=true;}
        }
        bool cancel(){const bool had=id_!=0;id_=0;queued_=false;return had;}
        uint64_t finish(uint32_t session,uint32_t submitted,uint32_t failed){
            if(!id_ || !queued_ || session_!=session || failed_!=failed || submitted_==submitted)return 0;
            const auto id=id_;cancel();return id;
        }
    };
    class WaitingLatch {
        uint64_t id_=0,received_=0;
    public:
        void reset(){id_=received_=0;}
        void requested(uint64_t id,uint64_t received){id_=id;received_=received;}
        bool should_notify(uint64_t id,uint64_t received){
            if(!id){reset();return false;}
            if(id_==id && received_==received)return false;
            requested(id,received);return true;
        }
    };
}
