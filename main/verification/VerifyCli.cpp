#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_cli_helpers(){
        AdvertResult r{};constexpr char t[]="CLI_TEST";
        auto expect=[&](bool ok,const char *label){if(ok){++r.passed;ESP_LOGI(t,"PASS: %s",label);}else{++r.failed;ESP_LOGE(t,"FAIL: %s",label);}};
        void *mem=heap_caps_malloc(sizeof(engine::CliRepository),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(mem!=nullptr,"32-slot CLI repository allocated in PSRAM");if(!mem)return r;
        auto *storage=new(mem) engine::CliRepository{};auto &repo=*storage;CliRecord v{};v.peer[0]=1;v.peer[31]=9;v.type=1;v.length=3;std::memcpy(v.text,"get",3);v.sender_timestamp=0x12345678;v.snr_q4=-12;v.path_len=0x41;
        auto resolve=[](const uint8_t *key){return key[0]==1&&key[31]==9;};
        CliRecord bad=v;bad.type=2;expect(!repo.retain(bad)&&repo.retain(v)&&repo.size()==1,"CLI type validation and separate repository");
        CliRecord got{};expect(repo.next(resolve,got)&&got.id== (cli_id_mask|1)&&got.length==3&&!std::memcmp(got.peer,v.peer,32),"stable CLI ID and full peer identity");
        MessageSyncCandidate c{};c.cli=got;uint8_t frame[258]{};
        const uint8_t modern[]={16,244,0,0,1,0,0,0,0,0,0x41,1,0x78,0x56,0x34,0x12,'g','e','t'};
        expect(companion::encode_message(c,3,frame,sizeof(frame))==sizeof(modern)&&!std::memcmp(frame,modern,sizeof(modern))&&companion::sync_id(c)==got.id,"modern CLI frame exact bytes");
        c.cli.type=3;const uint8_t legacy[]={7,1,0,0,0,0,0,0x41,3,0x78,0x56,0x34,0x12,'g','e','t'};
        expect(companion::encode_message(c,2,frame,sizeof(frame))==sizeof(legacy)&&!std::memcmp(frame,legacy,sizeof(legacy)),"legacy explicit CLI frame exact bytes");
        expect(!companion::encode_message(c,2,frame,5)&&!repo.complete(binary_id_mask|1)&&!repo.complete(1),"small MTU buffer and independent ID namespaces");
        companion::SyncTransfer transfer;transfer.prepare(got.id,7);transfer.queued(10,0);
        expect(!transfer.finish(7,10,0)&&!transfer.finish(7,11,1)&&!transfer.finish(8,11,0)&&repo.size()==1,"queue acceptance, failure and reconnect retain CLI");
        expect(repo.complete(transfer.finish(7,11,0))&&!repo.complete(got.id)&&repo.size()==0,"successful submission removes exact CLI ID once");
        v.text_before_id=5;v.binary_before_sequence=2;repo.retain(v);
        c={};c.message.id=5;engine::merge_cli_candidate(repo,resolve,c);const bool earlier_text=c.message.id==5&&!c.cli.id;
        c={};c.binary.id=binary_id_mask|2;engine::merge_cli_candidate(repo,resolve,c);const bool earlier_binary=c.binary.id!=0&&!c.cli.id;
        c={};c.message.id=6;engine::merge_cli_candidate(repo,resolve,c);const bool later_text=c.cli.id&&!c.message.id;
        c={};c.binary.id=binary_id_mask|3;engine::merge_cli_candidate(repo,resolve,c);
        expect(earlier_text&&earlier_binary&&later_text&&c.cli.id&&!c.binary.id,"three-repository chronological ordering including clock ties");
        expect(!repo.next([](const uint8_t *){return false;},got)&&repo.size()==1,"missing or ambiguous peer retained");
        repo.next(resolve,got);const auto stale=got.id;
        for(size_t i=0;i<engine::CliRepository::capacity;++i)repo.retain(v);
        expect(repo.size()==32&&repo.evictions()==1&&!repo.complete(stale),"32-record FIFO eviction and stale completion guard");
        engine::DataPushQueue push;AdvancedFrame f{};const uint8_t response[]{4,3,2,1,0x42};push.push_response(response,sizeof(response));push.session(true,7);push.push_response(response,sizeof(response));
        expect(push.pop(7,f)&&f.length==7&&f.bytes[0]==0x8c&&f.bytes[1]==0&&!std::memcmp(f.bytes+2,response,sizeof(response)),"generic response exact bytes; offline discarded");
        engine::AdvancedPending pending{};pending.command=57;pending.tag=123;pending.deadline=2000;std::memcpy(pending.key,v.peer,32);
        uint8_t other[32]{2};expect(!engine::unsolicited_allowed(pending,other,123)&&engine::unsolicited_allowed(pending,other,124)&&!engine::unsolicited_allowed(pending,v.peer,123),"wrong peer or unstarted request cannot masquerade as generic matching tag");
        storage->~CliRepository();meshcore_port::crypto::wipe(mem,sizeof(engine::CliRepository));heap_caps_free(mem);return r;
    }
    AdvertResult verify_cli_packets(){
        AdvertResult r{};constexpr char t[]="CLI_TEST";
        auto expect=[&](bool ok,const char *label){if(ok){++r.passed;ESP_LOGI(t,"PASS: %s",label);}else{++r.failed;ESP_LOGE(t,"FAIL: %s",label);}};
        void *am=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),*bm=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),*cm=heap_caps_malloc(sizeof(engine::CliRepository),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(am&&bm&&cm,"isolated upstream engines and CLI repository allocated in PSRAM");
        if(!am||!bm||!cm){if(am)heap_caps_free(am);if(bm)heap_caps_free(bm);if(cm)heap_caps_free(cm);return r;}
        auto *a=new(am) MessageFixture{};auto *b=new(bm) MessageFixture{};auto *repo=new(cm) engine::CliRepository{};
        AdvertFixtureRng ar(0x35),br(0x95);mesh::LocalIdentity ai(&ar),bi(&br);
        a->chat.self_id=ai;b->chat.self_id=bi;a->chat.begin();b->chat.begin();a->chat.advanced_mode=b->chat.advanced_mode=true;b->chat.cli=repo;
        engine::TransientPeer temp;a->chat.transient=&temp;engine::DataPushQueue push;a->chat.data_push=&push;push.session(true,9);
        const bool remote_known=b->chat.add_peer(ai);uint8_t zero[32]{};
        expect(remote_known&&!temp.allocate(a->chat,zero,1000)&&!temp.allocate(a->chat,ai.pub_key,1000)&&a->chat.getNumContacts()==0,"invalid/self key rejected and unknown peer absent");
        auto *peer=temp.allocate(a->chat,bi.pub_key,1000);
        expect(peer&&peer->type==ADV_TYPE_NONE&&peer->out_path_len==0&&a->chat.getNumContacts()==0&&temp.matches(bi.pub_key),"reserved anonymous slot zero-hop, no permanent contact");
        const uint8_t request[]{7,1};uint32_t tag=0,timeout=0;
        const bool queued=peer&&a->chat.sendAnonReq(*peer,request,sizeof(request),tag,timeout)!=MSG_SEND_FAILED;
        auto &pending=a->chat.advanced_pending;pending.command=57;pending.session=9;pending.tag=tag;pending.deadline=int64_t(a->ms.now)*1000+int64_t(timeout)*1000;std::memcpy(pending.key,bi.pub_key,32);
        pending.packet=&pending;
        expect(queued&&!temp.response_allowed(pending,bi.pub_key,tag,int64_t(a->ms.now)*1000),"queued anonymous request cannot accept response");
        pending.packet=nullptr;
        expect(temp.response_allowed(pending,bi.pub_key,tag,int64_t(a->ms.now)*1000)&&!temp.response_allowed(pending,ai.pub_key,tag,int64_t(a->ms.now)*1000)&&!temp.response_allowed(pending,bi.pub_key,tag+1,int64_t(a->ms.now)*1000)&&!temp.response_allowed(pending,bi.pub_key,tag,pending.deadline),"anonymous full-key, tag and deadline guards");
        expect(queued&&a->transfer(*b)&&b->pool.getOutboundTotal()==1&&b->transfer(*a)&&a->chat.advanced_reply.bytes[0]==0x8c&&a->chat.advanced_reply.bytes[6]==7&&!pending.active(),"genuine encrypted unknown-peer anonymous request and tagged response");
        temp.clear(a->chat);expect(!temp.active()&&!a->chat.lookupContactByPubKey(bi.pub_key,32)&&a->chat.getNumContacts()==0,"completion clears reserved slot without shifting table");
        peer=temp.allocate(a->chat,bi.pub_key,1001);const bool allocated=peer!=nullptr;temp.clear(a->chat);
        expect(allocated&&!a->chat.lookupContactByPubKey(bi.pub_key,32)&&a->chat.getNumContacts()==0,"cancel/timeout cleanup and reuse");
        const bool known=a->chat.add_peer(bi);peer=a->chat.lookupContactByPubKey(bi.pub_key,32);
        MessageSendResult sent{};const auto first=a->utc.getCurrentTimeUnique();
        const bool cli1=known&&peer&&engine::queue_cli_packet(a->chat,a->pool,*peer,first,1,0,"get",3,sent)==ESP_OK;
        const auto second=a->utc.getCurrentTimeUnique();const bool distinct=second>first;
        expect(cli1&&!sent.expected_ack&&!sent.message_id&&sent.timeout_ms&&!sent.flood&&a->transfer(*b)&&repo->size()==1&&distinct,"encrypted CLI_DATA, unique RTC time, no ACK tracker");
        if(peer)peer->out_path_len=OUT_PATH_UNKNOWN;
        const bool cli3=peer&&engine::queue_cli_packet(a->chat,a->pool,*peer,second,3,0,"get",3,sent)==ESP_OK;
        expect(cli3&&sent.flood&&!sent.expected_ack&&a->transfer(*b)&&repo->size()==2&&b->pool.getOutboundTotal()==0&&!a->inbox.size()&&!b->inbox.size(),"encrypted CLI_COMMAND flood, no automatic execution or ACK and no text record");
        CliRecord got{};const auto eligible=[&](const uint8_t *key){return !std::memcmp(key,ai.pub_key,32);};
        const bool first_record=repo->next(eligible,got)&&got.type==1&&got.sender_timestamp==first&&got.path_len==0xff&&repo->complete(got.id);
        expect(first_record&&repo->next(eligible,got)&&got.type==3&&got.sender_timestamp==second&&got.path_len!=0xff,"both receive types retain precise wire metadata");
        // A genuine encrypted unsolicited response from a permanent peer.
        uint8_t data[5]{1,2,3,4,0x42};auto *bp=b->chat.lookupContactByPubKey(ai.pub_key,32);mesh::Packet *packet=bp?b->chat.createDatagram(PAYLOAD_TYPE_RESPONSE,bp->id,bp->getSharedSecret(b->chat.self_id),data,sizeof(data)):nullptr;
        if(packet){uint8_t path[1]{};b->chat.sendDirect(packet,path,0);}
        AdvancedFrame frame{};expect(packet&&b->transfer(*a)&&push.pop(9,frame)&&frame.bytes[0]==0x8c&&frame.bytes[6]==0x42&&!pending.active(),"encrypted unsolicited permanent-peer response forwarded");
        expect(a->pool.getFreeCount()==32&&b->pool.getFreeCount()==32&&!a->pool.invalid_operations()&&!b->pool.invalid_operations()&&!a->radio.unexpected_tx&&!b->radio.unexpected_tx,"CLI and anonymous exchanges recover all packet slots");
        // Verify real upstream signed-advertisement promotion in a separate fixture.
        a->~MessageFixture();b->~MessageFixture();repo->~CliRepository();meshcore_port::crypto::wipe(am,sizeof(MessageFixture));meshcore_port::crypto::wipe(bm,sizeof(MessageFixture));meshcore_port::crypto::wipe(cm,sizeof(engine::CliRepository));heap_caps_free(am);heap_caps_free(bm);heap_caps_free(cm);
        void *fm=heap_caps_malloc(sizeof(AdvertFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        bool promoted=false,manual_retained=false;
        if(fm){auto *f=new(fm) AdvertFixture{};f->chat.self_id=ai;f->chat.begin();engine::TransientPeer reserved;
            const bool seeded=reserved.allocate(f->chat,bi.pub_key,1000)!=nullptr;
            const bool manual=seeded&&f->chat.inject_advert(bi,2001,ADV_TYPE_CHAT,"Discovered peer");
            const bool restored=reserved.restore_if_missing(f->chat,2000);
            const auto *still_temp=f->chat.lookupContactByPubKey(bi.pub_key,32);
            manual_retained=manual&&restored&&still_temp&&still_temp->type==ADV_TYPE_NONE&&f->chat.getNumContacts()==0;
            f->chat.auto_add=true;
            const bool advert=manual_retained&&f->chat.inject_advert(bi,2002,ADV_TYPE_CHAT,"Promoted peer");
            reserved.clear(f->chat);const auto *permanent=f->chat.lookupContactByPubKey(bi.pub_key,32);
            promoted=advert&&permanent&&permanent->type==ADV_TYPE_CHAT&&f->chat.getNumContacts()==1&&f->pool.getFreeCount()==32;
            f->~AdvertFixture();meshcore_port::crypto::wipe(fm,sizeof(AdvertFixture));heap_caps_free(fm);
        }
        expect(manual_retained,"manual discovery preserves active temporary peer without adding contact");
        expect(promoted,"signed advertisement promotes reserved peer and cleanup preserves permanent slot");
        meshcore_port::crypto::wipe(&ai,sizeof(ai));meshcore_port::crypto::wipe(&bi,sizeof(bi));return r;
    }

}
