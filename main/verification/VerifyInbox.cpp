#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_inbox(){
        AdvertResult result{};constexpr char inbox_tag[]="INBOX_TEST";
        auto expect=[&](bool ok,const char *label){
            if(ok){++result.passed;ESP_LOGI(inbox_tag,"PASS: %s",label);}
            else{++result.failed;ESP_LOGE(inbox_tag,"FAIL: %s",label);}
        };
        using Inbox=engine::MessageInbox;
        void *memory=heap_caps_malloc(sizeof(Inbox),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(memory!=nullptr,"isolated repository allocated in PSRAM");
        if(!memory)return result;
        auto *in=new(memory) Inbox{};
        expect(in->status().retention_seconds==86400 && in->deadline()<0 && in->size()==0,"default retention and no empty-inbox deadline");
        MessageRecord r{};r.conversation[0]=1;r.sender_timestamp=1;r.local_us=1000000;std::strcpy(r.text,"private");
        bool inserted=false;const auto first=in->retain(r,inserted).id;const auto dm=Inbox::conversation_id(r);
        uint64_t notice=0;expect(inserted && in->status().new_messages==1 && in->status().unread_count==1 && in->pop_received_notice(notice) && notice==first && in->deadline()<0,"new incoming ID, unread and notification; unsynced has no deadline");
        const auto initial_revision=in->revision();r.local_us+=1000;
        expect(in->retain(r,inserted).id==first && !inserted && in->revision()==initial_revision && !in->pop_received_notice(notice),"logical retry does not change inbox or notification");
        r.kind=MessageKind::signed_direct;r.sender_timestamp=2;const auto second=in->retain(r,inserted).id;
        r.kind=MessageKind::channel;r.sender_timestamp=3;r.local_us=3000000;r.companion_synced=true;r.outgoing=true;r.watch_read=true;
        const auto third=in->retain(r,inserted).id;const auto group=Inbox::conversation_id(r);ConversationInfo c{};
        expect(in->status().conversation_count==2 && in->conversation_at(0,in->revision(),c) && c.id.channel && c.latest_message_id==third && c.message_count==1,"private and channel identity separate; latest activity first");
        expect(in->conversation_at(1,in->revision(),c) && !c.id.channel && c.message_count==2 && c.unread_count==2 && c.latest_message_id==second,"plain and signed private messages share conversation");
        MessageInfo page[2]{};size_t written=0;const auto rev=in->revision();
        expect(in->page(dm,0,page,1,rev,written) && written==1 && page[0].id==second && in->page(dm,second,page,1,rev,written) && written==1 && page[0].id==first,"bounded newest-first cursor pages");
        in->reset_new_counter();expect(in->status().new_messages==0 && in->status().unread_count==2 && !in->page(dm,0,page,1,rev,written),"reset counter independent of read state; stale revision rejected");
        expect(in->mark_read(first) && in->status().unread_count==1 && in->status().unsynced_count==2 && in->mark_conversation_read(dm) && in->status().unread_count==0 && in->status().unsynced_count==2,"read individual/conversation does not synchronize");
        expect(!in->set_retention(0) && !in->set_retention(max_message_retention_seconds+1) && in->set_retention(2) && in->deadline()==5000000 && in->expire(4999999)==0,"validated retention and exact monotonic deadline");
        expect(in->expire(5000000)==1 && !in->find(third) && in->find(first) && in->find(second) && in->status().conversation_count==1 && in->deadline()<0,"synchronized expiry removes empty conversation and preserves old unsynced messages");
        expect(in->mark_synced(second) && in->deadline()==3001000 && in->expire(5000000)==1 && !in->find(second) && in->find(first),"late synchronization of already old message becomes immediately eligible");
        expect(in->conversation_at(0,in->revision(),c) && c.latest_message_id==first && c.message_count==1 && in->page(group,0,page,1,in->revision(),written) && written==0,"latest-summary fallback and empty page after expiry");
        // Simulate a driver-owned response referencing the first message.
        companion::SyncTransfer in_flight;in_flight.prepare(first,7);in_flight.queued(10,0);
        r={};r.outgoing=true;r.watch_read=true;r.companion_synced=true;r.local_us=6000000;r.kind=MessageKind::channel;
        // The target watchdog observed idle starvation in this tight PSRAM
        // stress loop. Block periodically, rather than disable the watchdog or
        // change production insertion behavior. Two ticks allow idle to run
        // even when a delay begins immediately before a tick boundary.
        for(unsigned n=0;n<1000;++n){
            r.sender_timestamp=100+n;r.conversation[0]=uint8_t(n);r.conversation[1]=uint8_t(n>>8);in->retain(r,inserted);
            if((n+1)%16==0)vTaskDelay(2);
        }
        const auto completed=in_flight.finish(7,11,0);
        expect(in->size()==1000 && in->status().conversation_count==1000 && !in->find(first) && in->evictions()==1 && in->unsynced_evictions()==1 &&
            completed==first && !in->mark_synced(completed),"1000 distinct conversations; oldest eviction, slot reuse and stale sync completion");
        expect(in->expire(8000000)==1000 && in->size()==0 && in->status().conversation_count==0 && in->deadline()<0 && in->status().expired==1002 && in->status().unsynced_count==0,"bulk expiry and index/deadline recovery");
        in->~Inbox();meshcore_port::crypto::wipe(memory,sizeof(Inbox));heap_caps_free(memory);return result;
    }

}
