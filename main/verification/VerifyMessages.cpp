#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_messages(){
        AdvertResult result{};constexpr char message_tag[]="MESSAGE_TEST";
        auto expect=[&](bool ok,const char *label){
            if(ok){++result.passed;ESP_LOGI(message_tag,"PASS: %s",label);}
            else{++result.failed;ESP_LOGE(message_tag,"FAIL: %s",label);}
        };
        void *am=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        void *bm=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(am && bm,"two isolated native protocol engines, inboxes and trackers in PSRAM");
        if(!am || !bm){if(am)heap_caps_free(am);if(bm)heap_caps_free(bm);return result;}
        auto *a=new(am) MessageFixture{};auto *b=new(bm) MessageFixture{};
        AdvertFixtureRng ar(0x35),br(0x95);mesh::LocalIdentity ai(&ar),bi(&br);
        a->chat.self_id=ai;b->chat.self_id=bi;a->chat.begin();b->chat.begin();
        expect(a->chat.add_peer(bi) && b->chat.add_peer(ai),"mutual isolated contacts with real upstream identities");
        MessageSendResult first{},retry{},bad{},flood{};MessageConfirmation confirmation{};
        const bool direct=a->chat.queue_private(bi.pub_key,1001,0,"Direct test",first) && !first.flood && a->transfer(*b);
        const auto *received=b->inbox.find(b->chat.last_id);
        expect(direct && received && !std::strcmp(received->text,"Direct test") && b->inbox.size()==1 && b->pool.getOutboundTotal()==1,
            "encrypted zero-hop private text retained before upstream ACK");
        expect(b->transfer(*a) && a->inbox.find(first.message_id) && a->inbox.find(first.message_id)->delivery==MessageDelivery::acknowledged &&
            a->tracker.pop_confirmation(confirmation) && confirmation.ack==first.expected_ack,"matching ACK confirms the stable outgoing record");
        const auto received_id=b->chat.last_id;
        expect(a->chat.queue_private(bi.pub_key,1001,1,"Direct test",retry) && retry.message_id==first.message_id && a->transfer(*b) &&
            b->chat.last_id==received_id && b->inbox.size()==1 && b->pool.getOutboundTotal()==1,"retry deduplicated but new upstream ACK generated");
        expect(b->transfer(*a) && a->tracker.pop_confirmation(confirmation) && confirmation.ack==retry.expected_ack,"retry ACK token remains independently matchable");
        expect(a->chat.queue_private(bi.pub_key,1002,0,"Damaged MAC",bad) && a->transfer(*b,true) && b->inbox.size()==1 && b->pool.getOutboundTotal()==0,
            "corrupted encrypted packet cannot create message or ACK");
        auto *ap=a->chat.lookupContactByPubKey(bi.pub_key,32);auto *bp=b->chat.lookupContactByPubKey(ai.pub_key,32);
        if(ap)ap->out_path_len=0xff;
        if(bp)bp->out_path_len=0xff;
        expect(ap && bp && a->chat.queue_private(bi.pub_key,1003,0,"Flood test",flood) && flood.flood && a->transfer(*b) && b->pool.getOutboundTotal()==1 &&
            b->pool.getOutboundByIdx(0)->getPayloadType()==PAYLOAD_TYPE_PATH,"flood message produces upstream encrypted path return with ACK");
        expect(b->transfer(*a) && ap && ap->out_path_len==0 && a->chat.path_updates>0 && a->inbox.find(flood.message_id) &&
            a->inbox.find(flood.message_id)->delivery==MessageDelivery::acknowledged && a->tracker.pop_confirmation(confirmation) && confirmation.ack==flood.expected_ack,
            "authenticated returned path learned and embedded ACK matched");
        expect(a->pool.getOutboundTotal()==1 && a->transfer(*b) && bp && bp->out_path_len==0 && b->chat.path_updates>0,"reciprocal direct path learned");
        ChannelDetails channel{};std::strcpy(channel.name,"Fixture group");for(size_t i=0;i<16;++i)channel.channel.secret[i]=uint8_t(i+1);
        const bool channels=a->chat.setChannel(0,channel) && b->chat.setChannel(0,channel) && a->chat.getChannel(0,channel);
        expect(channels && a->chat.sendGroupMessage(1004,channel.channel,"Fixture A","Group text",10) && a->transfer(*b) &&
            b->inbox.find(b->chat.last_id) && !std::strcmp(b->inbox.find(b->chat.last_id)->text,"Fixture A: Group text") && b->pool.getOutboundTotal()==0,
            "genuine encrypted channel text retained without ACK");
        const auto inbox_before=b->inbox.size();ChannelDetails other=channel;other.channel.secret[0]^=1;
        expect(b->chat.setChannel(0,other) && a->chat.sendGroupMessage(1005,channel.channel,"Fixture A","Wrong key",9) && a->transfer(*b) &&
            b->inbox.size()==inbox_before,"unconfigured channel key cannot deliver group text");
        const uint8_t malformed[]={0x82,0,0};const uint8_t valid[]={0,0};
        expect(!engine::valid_encrypted_path_data(malformed,sizeof(malformed),PAYLOAD_TYPE_ACK) && engine::valid_encrypted_path_data(valid,sizeof(valid),PAYLOAD_TYPE_ACK),
            "malformed decrypted path length rejected before upstream parser");
        MessageRecord filler{};filler.conversation[0]=0xfa;std::strcpy(filler.text,"Capacity fixture");bool inserted=false;
        // Yield CPU time to the idle task during the synthetic burst. These are
        // isolated objects: no live engine lock or hardware session is held.
        for(size_t i=0;i<engine::MessageInbox::capacity;++i){
            filler.sender_timestamp=uint32_t(i+4000);b->inbox.retain(filler,inserted);
            if((i+1)%16==0)vTaskDelay(2);
        }
        expect(b->inbox.size()==engine::MessageInbox::capacity && b->inbox.find(received_id)==nullptr && b->inbox.unsynced_evictions()>0,
            "full 1000-message inbox evicts oldest even if unsynchronized");
        a->tracker.expire(int64_t(a->ms.now+1000000)*1000,a->inbox);
        expect(a->inbox.find(bad.message_id) && a->inbox.find(bad.message_id)->delivery==MessageDelivery::timed_out &&
            a->pool.getFreeCount()==32 && b->pool.getFreeCount()==32 && a->pool.invalid_operations()==0 && b->pool.invalid_operations()==0 &&
            a->radio.unexpected_tx==0 && b->radio.unexpected_tx==0,"timeout recorded; every packet released without real RF transmission");
        meshcore_port::crypto::wipe(&channel,sizeof(channel));meshcore_port::crypto::wipe(&other,sizeof(other));
        meshcore_port::crypto::wipe(&ai,sizeof(ai));meshcore_port::crypto::wipe(&bi,sizeof(bi));
        a->~MessageFixture();b->~MessageFixture();meshcore_port::crypto::wipe(am,sizeof(MessageFixture));meshcore_port::crypto::wipe(bm,sizeof(MessageFixture));
        heap_caps_free(am);heap_caps_free(bm);return result;
    }
}
