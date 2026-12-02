#include "PacketFixtures.h"
#include "IntegrationStateChecks.h"

namespace watch_verification {
    namespace {
        constexpr char tag[]="INTEGRATION_TEST";
        struct MixedFixture {
            engine::BinaryRepository binary{};
            engine::CliRepository cli{};
            engine::MessageSyncIndex index{};
        };
        template<class T> struct Isolated {
            T *p=nullptr;
            Isolated(){if(void *m=heap_caps_malloc(sizeof(T),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT))p=new(m) T{};}
            ~Isolated(){if(p){p->~T();meshcore_port::crypto::wipe(p,sizeof(T));heap_caps_free(p);}}
            Isolated(const Isolated&)=delete;
            Isolated& operator=(const Isolated&)=delete;
        };
        template<class Expect> void verify_mixed(Expect expect){
            // Genuine upstream crypto in two independent fake-radio engines.
            Isolated<MixedFixture> mixed;Isolated<MessageFixture> left,right;
            expect(left.p&&right.p&&mixed.p,"isolated mixed-protocol engines and repositories allocated in PSRAM");
            if(!left.p||!right.p||!mixed.p)return;
            auto &a=*left.p;auto &b=*right.p;auto &m=*mixed.p;
            AdvertFixtureRng ar(0x35),br(0x95);mesh::LocalIdentity ai(&ar),bi(&br);
            a.chat.self_id=ai;b.chat.self_id=bi;a.chat.begin();b.chat.begin();
            b.chat.binary=&m.binary;b.chat.cli=&m.cli;
            ChannelDetails ch{};std::strcpy(ch.name,"Integration fixture");for(unsigned i=0;i<16;++i)ch.channel.secret[i]=uint8_t(i+1);
            const bool ready=a.chat.add_peer(bi)&&b.chat.add_peer(ai)&&a.chat.setChannel(0,ch)&&b.chat.setChannel(0,ch);
            uint8_t channel_key[32]{1};m.index.add_contact(ai.pub_key);m.index.sort_contacts();m.index.set_channel(0,channel_key);
            expect(ready,"mutual fixture contacts and matching encrypted channel");
            auto next=[&](MessageSyncCandidate &c){
                b.inbox.next_unsynced([&](const MessageInfo &r,uint8_t &s){return m.index.resolve(r,s);},c);
                engine::merge_binary_candidate(m.binary,[&](const uint8_t *k,uint8_t &s){return m.index.resolve_channel(k,s);},b.inbox.latest_received_id(),c);
                return engine::merge_cli_candidate(m.cli,[&](const uint8_t *k){return m.index.resolve_peer(k);},c);
            };
            auto complete=[&](uint64_t id){
                if(id&binary_id_mask)return m.binary.complete(id);
                if(id&cli_id_mask)return m.cli.complete(id);
                return id&&b.inbox.mark_synced(id);
            };
            MessageSendResult tx{};MessageConfirmation confirmation{};
            auto text=[&](const char *s){const auto stamp=a.utc.getCurrentTimeUnique();return a.chat.queue_private(bi.pub_key,stamp,0,s,tx)&&a.transfer(b)&&b.transfer(a)&&a.tracker.pop_confirmation(confirmation)&&confirmation.ack==tx.expected_ack;};
            auto binary=[&](uint8_t value){uint8_t frame[]{62,0,0,0x34,0x12,0,value};engine::DataCommand d{};return engine::parse_data_command(frame,sizeof(frame),d)&&engine::queue_data_packet(a.chat,a.pool,d)==ESP_OK&&a.transfer(b);};
            auto cli=[&](){auto *peer=a.chat.lookupContactByPubKey(bi.pub_key,32);MessageSendResult sent{};const auto stamp=a.utc.getCurrentTimeUnique();return peer&&engine::queue_cli_packet(a.chat,a.pool,*peer,stamp,1,0,"get",3,sent)==ESP_OK&&a.transfer(b);};
            const bool t1=ready&&text("first");const auto first=b.chat.last_id;
            const bool b1=t1&&binary(0x41);const bool c1=b1&&cli();
            const bool t2=c1&&text("second");const auto second=b.chat.last_id;
            const bool b2=t2&&binary(0x42);
            expect(t1&&b1&&c1&&t2&&b2&&first&&second>first&&b.inbox.size()==2&&m.binary.size()==2&&m.cli.size()==1,"encrypted text, binary and CLI interleave without sharing inbox slots");
            MessageSyncCandidate c{};uint8_t frame[258]{};companion::SyncTransfer transfer;
            const bool chosen=next(c)&&c.message.id==first&&companion::encode_message(c,2,frame,sizeof(frame))&&frame[0]==7&&companion::encode_message(c,14,frame,sizeof(frame))&&frame[0]==16;
            expect(chosen,"oldest text selected with both legacy and modern wire frames");
            transfer.prepare(first,7);transfer.queued(10,0);
            const bool no_commit=!transfer.finish(7,10,0)&&!transfer.finish(7,11,1)&&!transfer.finish(8,11,0)&&transfer.cancel();
            expect(no_commit&&next(c)&&c.message.id==first&&b.inbox.status().unsynced_count==2,"failed or old-session submission retains earliest text ahead of binary and CLI");
            transfer.prepare(first,8);transfer.queued(11,1);const auto text_id=transfer.finish(8,12,1);
            expect(text_id==first&&complete(text_id)&&next(c)&&c.binary.id==(binary_id_mask|1)&&c.binary.length==2&&c.binary.payload[0]==0&&c.binary.payload[1]==0x41&&companion::encode_message(c,14,frame,sizeof(frame))==11&&frame[0]==27,"successful text completion exposes exact next binary record");
            const auto bin_id=c.binary.id;
            // Route replacement is observed before selection; no saved slot is trusted.
            m.index.clear_channels();const bool skipped=next(c)&&c.cli.id==(cli_id_mask|1);
            m.index.set_channel(7,channel_key);
            expect(skipped&&next(c)&&c.binary.id==bin_id&&c.channel_slot==7&&companion::encode_message(c,14,frame,sizeof(frame))==11&&frame[4]==7,"unresolved binary retained and resolved to current channel slot");
            transfer.prepare(bin_id,8);transfer.queued(12,1);const bool old_bin=!transfer.finish(9,13,1)&&transfer.cancel();
            transfer.prepare(bin_id,9);transfer.queued(13,1);const auto delivered_bin=transfer.finish(9,14,1);
            expect(old_bin&&delivered_bin==bin_id&&complete(delivered_bin)&&!m.binary.complete(bin_id)&&next(c)&&c.cli.id==(cli_id_mask|1)&&companion::encode_message(c,14,frame,sizeof(frame))&&frame[0]==16,"binary reconnect recovery commits once then selects CLI before later text");
            const auto cli_id=c.cli.id;
            expect(complete(cli_id)&&!m.cli.complete(cli_id)&&next(c)&&c.message.id==second&&complete(second)&&next(c)&&c.binary.id==(binary_id_mask|2)&&c.binary.payload[1]==0x42&&complete(c.binary.id)&&!next(c),"merged delivery order drains CLI, second text and second binary exactly once");
            const auto in=b.inbox.status();
            expect(in.count==2&&in.unread_count==2&&in.unsynced_count==0&&in.new_messages==2&&m.binary.size()==0&&m.cli.size()==0,"sync preserves retained text and watch unread state");
            // Evict records in each independent namespace while an old completion is pending.
            BinaryRecord bin{};bin.channel[0]=1;bin.length=1;bin.payload[0]=0x51;bin.text_before_id=b.inbox.latest_received_id();
            CliRecord line{};std::memcpy(line.peer,ai.pub_key,32);line.type=1;line.length=3;std::memcpy(line.text,"get",3);line.text_before_id=bin.text_before_id;
            const bool seeded=m.binary.retain(bin)&&m.cli.retain(line);BinaryRecord stale_bin{};CliRecord stale_cli{};uint8_t slot=0xff;
            const bool had=seeded&&m.binary.next([&](const uint8_t *k,uint8_t &s){return m.index.resolve_channel(k,s);},stale_bin,slot)&&m.cli.next([&](const uint8_t *k){return m.index.resolve_peer(k);},stale_cli);
            bool filled=true;for(size_t i=0;i<engine::BinaryRepository::capacity;++i)filled=m.binary.retain(bin)&&filled;
            for(size_t i=0;i<engine::CliRepository::capacity;++i)filled=m.cli.retain(line)&&filled;
            expect(had&&filled&&m.binary.size()==64&&m.cli.size()==32&&m.binary.evictions()==1&&m.cli.evictions()==1&&!m.binary.complete(stale_bin.id)&&!m.cli.complete(stale_cli.id)&&!m.binary.complete(stale_cli.id)&&!m.cli.complete(stale_bin.id),"stale completion after independent FIFO eviction cannot remove reused slot or cross namespaces");
            // Packet slot receive metadata must survive outbound scheduling and wraparound.
            auto *rx=a.pool.allocNew();auto *out=a.pool.allocNew();bool signal=false;
            if(rx&&out){a.pool.record_signal(rx,-103,-6);a.pool.queueInbound(rx,2);a.pool.queueOutbound(out,1,UINT32_MAX);
                const bool early=!a.pool.getNextInbound(UINT32_MAX-1)&&!a.pool.getNextOutbound(UINT32_MAX-1);
                auto *sent=a.pool.getNextOutbound(UINT32_MAX);auto *got=a.pool.getNextInbound(2);const auto s=a.pool.receive_signal(got);
                signal=early&&sent==out&&got==rx&&s.valid&&s.rssi==-103&&s.snr==-6;
                if(sent)a.pool.free(sent);
                if(got)a.pool.free(got);
            }else{if(rx)a.pool.free(rx);if(out)a.pool.free(out);}
            expect(signal,"delayed inbound metadata survives overlapping outbound deadline and clock wrap");
            expect(a.pool.getFreeCount()==32&&b.pool.getFreeCount()==32&&!a.pool.invalid_operations()&&!b.pool.invalid_operations()&&!a.radio.unexpected_tx&&!b.radio.unexpected_tx,"mixed exchange recovers both isolated packet pools without RF access");
            // Force overflow in the real inbox's staged received-notice queue, not the live EventBus.
            uint64_t notice=0;while(b.inbox.pop_received_notice(notice)){}
            const auto drops=b.inbox.status().received_event_drops;bool inserted=true;uint64_t last=0;
            for(unsigned i=0;i<20;++i){MessageRecord msg{};msg.conversation[0]=0x61;msg.conversation[31]=0x62;msg.sender_timestamp=5000+i;std::strcpy(msg.text,"notice");bool fresh=false;last=b.inbox.retain(msg,fresh).id;inserted=inserted&&fresh;}
            unsigned notices=0;while(b.inbox.pop_received_notice(notice))++notices;
            MessageInfo recovered{};const auto status=b.inbox.status();
            expect(inserted&&notices==16&&status.received_event_drops==drops+4&&b.inbox.read(last,recovered)&&recovered.id==last&&status.count==22,"notice saturation counts lost edges while authoritative inbox still retrieves latest message");
            meshcore_port::crypto::wipe(&ai,sizeof(ai));meshcore_port::crypto::wipe(&bi,sizeof(bi));meshcore_port::crypto::wipe(&ch,sizeof(ch));
        }
        template<class Expect> void verify_live_reads(Expect expect){
            // Read-only: never issue commands, change settings, inject RF or fill the live EventBus.
            bool storage_ok=true,inbox_ok=true,guards=true;unsigned stable=0;int64_t longest=0;
            for(unsigned round=0;round<48;++round){
                const auto started=scheduler::now_us();const auto s=get_storage_status();ContactRecord contact{};ChannelInfo channel{};
                const bool bounds=s.contact_count<=storage_config::max_contacts&&s.channel_count<=storage_config::max_channels;
                const bool first=s.contact_count==0||get_contact(0,s.contact_revision,contact);
                const bool ch=get_channel(0,s.channel_revision,channel);const auto after=get_storage_status();
                if(s.loaded&&after.loaded&&s.contact_revision==after.contact_revision&&s.channel_revision==after.channel_revision){++stable;storage_ok=storage_ok&&bounds&&first&&ch;}
                guards=guards&&!get_contact(storage_config::max_contacts,s.contact_revision,contact)&&!get_channel(storage_config::max_channels,s.channel_revision,channel);
                const auto in=get_inbox_status();inbox_ok=inbox_ok&&in.ready&&in.count<=in.capacity&&in.conversation_count<=in.count&&in.unread_count<=in.count&&in.unsynced_count<=in.count;
                MessageInfo msg{};size_t written=123;
                guards=guards&&!get_message(0,msg)&&!get_messages(ConversationId{},0,&msg,message_page_capacity+1,in.revision,written)&&written==0;
                const auto elapsed=scheduler::now_us()-started;if(elapsed>longest)longest=elapsed;
                vTaskDelay(1); // let the owner and Main run; not a lock-hold timing measurement
            }
            expect(stable>0&&storage_ok,"repeated public dataset reads agree at stable revisions while owner is running");
            expect(inbox_ok&&guards,"public inbox invariants and out-of-range guards under repeated reads");
            ESP_LOGI(tag,"Read-only snapshot samples=48 stable=%u maximum sample elapsed=%lld us (includes scheduling; not mutex hold time)",stable,static_cast<long long>(longest));
        }
    }
    bool run_integration_verification(){
        AdvertResult r{};auto expect=[&](bool ok,const char *label){if(ok){++r.passed;ESP_LOGI(tag,"PASS: %s",label);}else{++r.failed;ESP_LOGE(tag,"FAIL: %s",label);}};
        void *scratch=heap_caps_malloc(companion::SigningSession::capacity,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(scratch!=nullptr,"verification signing scratch allocated in PSRAM");
        if(scratch){integration::verify_state_checks(expect,static_cast<uint8_t*>(scratch));meshcore_port::crypto::wipe(scratch,companion::SigningSession::capacity);heap_caps_free(scratch);}
        verify_mixed(expect);verify_live_reads(expect);
        constexpr unsigned expected=35;
        ESP_LOGI(tag,"FINISHED passed=%u failed=%u expected=%u (isolated fixtures plus read-only public snapshots)",r.passed,r.failed,expected);
        return r.failed==0&&r.passed==expected;
    }
}
