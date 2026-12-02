#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_sync(){
        AdvertResult result{};constexpr char sync_tag[]="SYNC_TEST";
        auto expect=[&](bool ok,const char *label){
            if(ok){++result.passed;ESP_LOGI(sync_tag,"PASS: %s",label);}
            else{++result.failed;ESP_LOGE(sync_tag,"FAIL: %s",label);}
        };
        struct Fixture {engine::MessageInbox inbox;engine::MessageSyncIndex index;};
        void *memory=heap_caps_malloc(sizeof(Fixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(memory!=nullptr,"isolated inbox and routing metadata in PSRAM");
        if(!memory)return result;
        auto *f=new(memory) Fixture{};auto &in=f->inbox;auto &index=f->index;
        auto next=[&](MessageSyncCandidate &out){return in.next_unsynced([&](const MessageInfo &r,uint8_t &slot){return index.resolve(r,slot);},out);};
        MessageSyncCandidate c{};bool inserted=false;
        expect(!next(c),"empty inbox has no eligible response");
        MessageRecord r{};r.conversation[0]=1;r.conversation[31]=11;r.sender_timestamp=1;r.local_us=1000000;std::strcpy(r.text,"missing");
        const auto missing=in.retain(r,inserted).id;uint8_t missing_key[32];std::memcpy(missing_key,r.conversation,32);
        r={};for(unsigned b=0;b<6;++b)r.conversation[b]=uint8_t(0x20+b);r.conversation[31]=12;
        uint8_t peer[32];std::memcpy(peer,r.conversation,32);index.add_contact(peer);index.sort_contacts();
        r.sender_timestamp=0x44332211;r.local_us=2000000;r.snr_db=-3.25f;r.path_len=0xff;std::strcpy(r.text,"hi");
        const auto dm=in.retain(r,inserted).id;
        r.kind=MessageKind::signed_direct;r.sender_timestamp=0x88776655;r.path_len=0x41;r.signed_sender_prefix[0]=9;r.signed_sender_prefix[3]=6;
        const auto signed_dm=in.retain(r,inserted).id;
        r={};r.kind=MessageKind::channel;r.conversation[0]=3;r.conversation[31]=13;r.sender_timestamp=5;r.local_us=3000000;r.path_len=2;r.snr_db=2.5f;
        std::strcpy(r.text,"Peer: hi");uint8_t channel_key[32];std::memcpy(channel_key,r.conversation,32);index.set_channel(4,channel_key);
        const auto channel=in.retain(r,inserted).id;
        r.outgoing=true;r.watch_read=true;r.companion_synced=true;r.sender_timestamp=6;
        const auto outgoing=in.retain(r,inserted).id;
        expect(next(c) && c.message.id==dm && c.latest_received_id==channel && in.find(missing) && !in.find(missing)->companion_synced,
            "oldest eligible incoming selected; missing peer retained; outgoing excluded");
        uint8_t bytes[258]{};
        const uint8_t modern[]={16,243,0,0,0x20,0x21,0x22,0x23,0x24,0x25,0xff,0,0x11,0x22,0x33,0x44,'h','i'};
        const uint8_t legacy[]={7,0x20,0x21,0x22,0x23,0x24,0x25,0xff,0,0x11,0x22,0x33,0x44,'h','i'};
        expect(companion::encode_message(c,3,bytes,sizeof(bytes))==sizeof(modern) && !std::memcmp(bytes,modern,sizeof(modern)),"modern private frame matches exact upstream bytes");
        expect(companion::encode_message(c,2,bytes,sizeof(bytes))==sizeof(legacy) && !std::memcmp(bytes,legacy,sizeof(legacy)),"legacy private frame matches exact upstream bytes");
        expect(companion::encode_message(c,3,bytes,sizeof(modern)-1)==0 && !in.find(dm)->companion_synced,"too-small frame buffer fails without truncation or mutation");
        companion::SyncTransfer transfer;transfer.prepare(dm,7);
        expect(!transfer.finish(7,11,0) && !in.find(dm)->companion_synced,"preparing response cannot commit synchronization");
        transfer.queued(10,0);
        expect(!transfer.finish(7,10,0) && !in.find(dm)->companion_synced,"queue acceptance alone cannot commit");
        expect(!transfer.finish(7,11,1) && transfer.cancel() && !in.find(dm)->companion_synced,"failed submission leaves record pending");
        transfer.prepare(dm,7);transfer.queued(11,1);
        expect(!transfer.finish(8,12,1) && transfer.cancel() && !in.find(dm)->companion_synced,"session change cannot commit old response");
        transfer.prepare(dm,8);transfer.queued(12,1);const auto revision=in.revision();const auto old=in.status();
        const auto delivered=transfer.finish(8,13,1);
        expect(delivered==dm && in.mark_synced(delivered) && in.revision()!=revision && in.size()==old.count && in.status().unread_count==old.unread_count &&
            in.status().new_messages==old.new_messages && in.status().unsynced_count+1==old.unsynced_count && !transfer.finish(8,13,1),"successful submission commits exactly one retained record, read/new unchanged");
        const uint8_t signed_expected[]={16,243,0,0,0x20,0x21,0x22,0x23,0x24,0x25,0x41,2,0x55,0x66,0x77,0x88,9,0,0,6,'h','i'};
        expect(next(c) && c.message.id==signed_dm && companion::encode_message(c,3,bytes,sizeof(bytes))==sizeof(signed_expected) && !std::memcmp(bytes,signed_expected,sizeof(signed_expected)),"signed private frame preserves room sender prefix and encoded path");
        expect(companion::encode_message(c,0,bytes,sizeof(bytes))==19 && bytes[0]==7 && bytes[8]==2 && bytes[13]==9 && bytes[16]==6,"legacy signed private frame");
        in.mark_synced(signed_dm);
        const uint8_t group_modern[]={17,10,0,0,4,2,0,5,0,0,0,'P','e','e','r',':',' ','h','i'};
        const uint8_t group_legacy[]={8,4,2,0,5,0,0,0,'P','e','e','r',':',' ','h','i'};
        expect(next(c) && c.message.id==channel && companion::encode_message(c,7,bytes,sizeof(bytes))==sizeof(group_modern) && !std::memcmp(bytes,group_modern,sizeof(group_modern)),"modern channel frame exact bytes");
        expect(companion::encode_message(c,1,bytes,sizeof(bytes))==sizeof(group_legacy) && !std::memcmp(bytes,group_legacy,sizeof(group_legacy)),"legacy channel frame exact bytes");
        index.clear_channels();uint8_t replacement[32]{};replacement[0]=9;index.set_channel(4,replacement);
        expect(!next(c) && !in.find(channel)->companion_synced && !in.find(missing)->companion_synced && in.find(outgoing)->companion_synced,"replaced or deleted channel skipped, not marked; no more eligible");
        index.set_channel(19,channel_key);
        expect(next(c) && c.message.id==channel && c.channel_slot==19 && companion::encode_message(c,3,bytes,sizeof(bytes))==sizeof(group_modern) && bytes[4]==19,"channel resolves current slot from opaque identity");
        index.add_contact(missing_key);uint8_t collision[32];std::memcpy(collision,missing_key,32);collision[31]^=1;index.add_contact(collision);index.sort_contacts();
        expect(next(c) && c.message.id==channel && in.find(missing) && !in.find(missing)->companion_synced,"ambiguous private prefix skipped without misattribution");
        index.clear_contacts();index.add_contact(missing_key);index.sort_contacts();
        expect(next(c) && c.message.id==missing && c.channel_slot==0xff,"restored unique peer becomes eligible in original order");
        companion::WaitingLatch latch;
        expect(latch.should_notify(missing,channel) && !latch.should_notify(missing,channel) && latch.should_notify(missing,channel+1) &&
            (latch.reset(),latch.should_notify(missing,channel+1)) && !latch.should_notify(0,channel+1),"waiting notification is edge-triggered and resets on reconnect");
        f->~Fixture();meshcore_port::crypto::wipe(memory,sizeof(Fixture));heap_caps_free(memory);return result;
    }

}
