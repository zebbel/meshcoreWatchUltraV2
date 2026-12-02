#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_data_helpers(){
        AdvertResult r{};constexpr char t[]="DATA_TEST";
        auto expect=[&](bool ok,const char *label){if(ok){++r.passed;ESP_LOGI(t,"PASS: %s",label);}else{++r.failed;ESP_LOGE(t,"FAIL: %s",label);}};
        engine::DataCommand d{};
        const uint8_t raw[]{25,0x41,1,2,0,1,0,2};
        expect(engine::parse_data_command(raw,sizeof(raw),d)&&d.path_len==0x41&&d.length==4&&d.payload[2]==0&&!engine::parse_data_command(raw,7,d),"raw data multibyte path and truncated input");
        const uint8_t control[]{55,0x80,2},bad_control[]{55,0x7f};
        expect(engine::parse_data_command(control,sizeof(control),d)&&d.length==2&&!engine::parse_data_command(bad_control,sizeof(bad_control),d)&&!engine::parse_data_command(control,1,d),"control requires high-bit type and nonempty payload");
        uint8_t group[5+binary_payload_max+1]{62,0,0xff,0x34,0x12};
        const bool max_group=engine::parse_data_command(group,sizeof(group)-1,d)&&d.type==0x1234&&d.length==binary_payload_max;
        expect(max_group&&!engine::parse_data_command(group,sizeof(group),d)&&engine::parse_data_command(group,5,d)&&d.length==0&&!engine::parse_data_command(group,4,d),"binary command permits empty and max payload, rejects overflow and short header");
        const uint8_t bad_path[]{62,0,0x42,1,2,3},reserved[]{62,0,0,0,0};
        expect(!engine::parse_data_command(bad_path,sizeof(bad_path),d)&&!engine::parse_data_command(reserved,sizeof(reserved),d),"binary command rejects truncated path and reserved type");
        uint8_t full[256]{65,7,0x3f,1,2,3,4,0x60}; // 254-byte transport-direct frame, 64-byte path, 184-byte payload
        expect(engine::parse_data_command(full,sizeof(full),d)&&d.length==254&&d.priority==7&&!engine::parse_data_command(full,7,d)&&!engine::parse_data_command(full,72,d),"maximum raw packet envelope and partial transport/path rejection");
        full[2]|=0x40;const bool future=!engine::parse_data_command(full,sizeof(full),d);full[2]&=0x3f;full[7]=0xc0;
        expect(future&&!engine::parse_data_command(full,sizeof(full),d)&&!engine::parse_data_command(nullptr,0,d),"future version, reserved path mode and null input rejected");
        const uint8_t binary_plain[]{1,2,2,0,0xff},bad_plain[]{1,2,3,0,0xff};
        expect(engine::valid_binary_plain(binary_plain,sizeof(binary_plain))&&!engine::valid_binary_plain(bad_plain,sizeof(bad_plain))&&!engine::valid_binary_plain(binary_plain,2),"binary plaintext length validation before upstream callback");
        void *mem=heap_caps_malloc(sizeof(engine::BinaryRepository),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(mem!=nullptr,"64-slot binary repository allocated in PSRAM");
        if(!mem)return r;
        auto *repo=new(mem) engine::BinaryRepository{};BinaryRecord v{};v.channel[0]=1;v.type=0x1234;v.length=3;v.payload[1]=0xff;v.payload[2]=0x42;v.path_len=0xff;v.snr_q4=-12;v.text_before_id=5;
        auto resolve=[](const uint8_t *key,uint8_t &slot){if(key[0]!=1)return false;slot=2;return true;};
        BinaryRecord record{};uint8_t slot=0xff;
        expect(repo->retain(v)&&repo->next(resolve,record,slot)&&slot==2&&(record.id&binary_id_mask)&&record.payload[0]==0&&record.payload[1]==0xff,"binary record retains opaque identity and embedded zero bytes");
        const auto first=record.id;const auto first_order=record.text_before_id;
        expect(!engine::binary_precedes(record,first_order)&&engine::binary_precedes(record,first_order+1)&&engine::binary_precedes(record,0),"combined oldest-first selection using preceding text ID, including ties");
        MessageSyncCandidate c{};c.binary=record;c.channel_slot=slot;uint8_t wire[258]{};
        const uint8_t expected[]{27,244,0,0,2,255,0x34,0x12,3,0,0xff,0x42};
        expect(companion::encode_message(c,3,wire,sizeof(wire))==sizeof(expected)&&!std::memcmp(wire,expected,sizeof(expected))&&companion::sync_id(c)==first&&!companion::encode_message(c,3,wire,11),"exact response 27 binary frame and no truncation");
        companion::SyncTransfer transfer;transfer.prepare(first,9);transfer.queued(10,0);
        expect(!transfer.finish(9,10,0)&&!transfer.finish(9,11,1)&&!transfer.finish(10,11,0)&&repo->size()==1,"queue acceptance, failure and generation change retain binary data");
        transfer.cancel();transfer.prepare(first,10);transfer.queued(20,1);
        expect(repo->complete(transfer.finish(10,21,1))&&!repo->size()&&!repo->complete(first),"successful submission removes exact binary ID once");
        v.channel[0]=2;repo->retain(v);v.channel[0]=1;repo->retain(v);
        expect(repo->next(resolve,record,slot)&&record.channel[0]==1&&repo->size()==2,"unresolved channel retained and eligible channel selected");
        const auto stale=record.id;for(unsigned i=0;i<64;++i)repo->retain(v);
        expect(repo->size()==64&&repo->evictions()==2&&!repo->complete(stale)&&!repo->complete(1),"bounded binary eviction and stale or text ID cannot remove replacement");
        repo->~BinaryRepository();heap_caps_free(mem);
        engine::DataPushQueue queue;AdvancedFrame f{};uint8_t frame[255]{};frame[254]=0x42;
        queue.push(0x88,5,-90,0,frame,sizeof(frame));queue.session(true,9);
        expect(!queue.pop(9,f),"diagnostics discarded while disconnected");
        queue.push(0x88,5,-90,0,frame,sizeof(frame));
        expect(queue.pop(9,f)&&f.length==258&&f.bytes[0]==0x88&&f.bytes[1]==20&&f.bytes[2]==166&&f.bytes[257]==0x42,"full-size raw logging frame and signed signal metadata");
        for(unsigned i=0;i<9;++i)queue.push(0x88,5,-90,0,frame,5);
        queue.push(0x8e,-3,-120,0,control+1,2);
        expect(queue.size()==8&&queue.dropped()==2&&queue.pop(9,f)&&f.bytes[0]==0x8e&&f.bytes[1]==244&&f.bytes[2]==136&&f.bytes[3]==0,"saturated diagnostics yield to control data");
        queue.session(true,10);expect(!queue.size()&&!queue.pop(9,f)&&queue.dropped()==9,"session change drops pending diagnostics");
        CompanionDataStats stats{};stats.error_flags=0x1234;stats.outbound=7;stats.sent_flood=3;stats.sent_direct=4;stats.recv_flood=5;stats.recv_direct=6;
        RadioStatus radio{};radio.signal_valid=true;radio.last_snr_db=-3;radio.last_rssi_dbm=-90;radio.tx_airtime_ms=2500;radio.rx_airtime_ms=3999;radio.packets_received=11;radio.packets_transmitted=7;radio.receive_errors=8;
        const uint8_t core[]{24,0,0x34,0x12,0x78,0x56,0x34,0x12,0x34,0x12,7};
        expect(companion::encode_stats(0,stats,radio,0x1234,0x12345678,wire,sizeof(wire))==11&&!std::memcmp(wire,core,11),"exact core stats fields including error flags and queue length");
        const uint8_t rf[]{24,1,0,0,166,244,2,0,0,0,3,0,0,0};
        expect(companion::encode_stats(1,stats,radio,0,0,wire,sizeof(wire))==14&&!std::memcmp(wire,rf,14),"exact radio stats with unknown noise floor and signed signals");
        const uint8_t packets[]{24,2,11,0,0,0,7,0,0,0,3,0,0,0,4,0,0,0,5,0,0,0,6,0,0,0,8,0,0,0};
        expect(companion::encode_stats(2,stats,radio,0,0,wire,sizeof(wire))==30&&!std::memcmp(wire,packets,30)&&!companion::encode_stats(3,stats,radio,0,0,wire,sizeof(wire))&&!companion::encode_stats(2,stats,radio,0,0,wire,29),"exact packet stats and invalid subtype/buffer guards");
        return r;
    }
    AdvertResult verify_data_packets(){
        AdvertResult r{};constexpr char t[]="DATA_TEST";
        auto expect=[&](bool ok,const char *label){if(ok){++r.passed;ESP_LOGI(t,"PASS: %s",label);}else{++r.failed;ESP_LOGE(t,"FAIL: %s",label);}};
        void *am=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),*bm=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        void *rm=heap_caps_malloc(sizeof(engine::BinaryRepository),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(am&&bm&&rm,"isolated upstream engines and binary repository allocated in PSRAM");
        if(!am||!bm||!rm){if(am)heap_caps_free(am);if(bm)heap_caps_free(bm);if(rm)heap_caps_free(rm);return r;}
        auto *a=new(am) MessageFixture{};auto *b=new(bm) MessageFixture{};auto *repo=new(rm) engine::BinaryRepository{};
        AdvertFixtureRng ar(0x37),br(0x97);mesh::LocalIdentity ai(&ar),bi(&br);a->chat.self_id=ai;b->chat.self_id=bi;a->chat.begin();b->chat.begin();
        engine::DataPushQueue push;push.session(true,9);b->chat.binary=repo;b->chat.data_push=&push;
        engine::ScopeSelection scope;scope.session(true,9);a->chat.data_scope=&scope;a->chat.default_scope[0]=7;
        auto queue=[&](const uint8_t *data,size_t n){engine::DataCommand d{};return engine::parse_data_command(data,n,d)&&engine::queue_data_packet(a->chat,a->pool,d)==ESP_OK;};
        AdvancedFrame f{};const uint8_t raw[]{25,0,1,0,2,3};
        expect(queue(raw,sizeof(raw))&&a->transfer(*b)&&push.pop(9,f)&&f.bytes[0]==0x84&&f.length==8&&f.bytes[3]==0xff&&f.bytes[5]==0&&push.pop(9,f)&&f.bytes[0]==0x88,"raw command through upstream packet and both receive/log frames");
        const uint8_t control[]{55,0x80,0x42};
        expect(queue(control,sizeof(control))&&a->transfer(*b)&&push.pop(9,f)&&f.bytes[0]==0x8e&&f.bytes[3]==0&&f.bytes[4]==0x80&&push.pop(9,f)&&f.bytes[0]==0x88,"control command through upstream zero-hop callback");
        const uint8_t raw_packet[]{65,3,uint8_t((PAYLOAD_TYPE_RAW_CUSTOM<<PH_TYPE_SHIFT)|ROUTE_TYPE_DIRECT),0,4,0,5,6};
        expect(queue(raw_packet,sizeof(raw_packet))&&a->transfer(*b)&&push.pop(9,f)&&f.bytes[0]==0x84&&f.bytes[4]==4&&push.pop(9,f)&&f.bytes[0]==0x88,"complete raw packet parsed by upstream and delivered");
        push.session(false,9); // subsequent binary reception occurs while app offline
        ChannelDetails ch{};std::strcpy(ch.name,"Binary fixture");for(unsigned i=0;i<16;++i)ch.channel.secret[i]=uint8_t(i+1);
        const bool channels=a->chat.setChannel(0,ch)&&b->chat.setChannel(0,ch)&&a->chat.getChannel(0,ch);
        expect(channels,"matching encrypted group configured in isolated engines");
        uint8_t override_frame[18]{54,0,9};scope.select(override_frame,18,9);
        uint8_t group[]{62,0,0xff,0x34,0x12,0,0xff,0x42};
        const bool queued=queue(group,sizeof(group));const auto *pkt=a->pool.getOutboundByIdx(0);
        const bool scoped=queued&&pkt&&pkt->getRouteType()==ROUTE_TYPE_TRANSPORT_FLOOD&&pkt->transport_codes[0]==engine::scope_transport_code(scope.effective(a->chat.default_scope),pkt->getPayloadType(),pkt->payload,pkt->payload_len)&&pkt->transport_codes[1]==0;
        BinaryRecord rec{};uint8_t slot=0xff;auto resolve=[](const uint8_t *,uint8_t &s){s=0;return true;};
        expect(scoped&&a->transfer(*b)&&repo->next(resolve,rec,slot)&&rec.type==0x1234&&rec.length==3&&rec.payload[0]==0&&rec.payload[1]==0xff&&repo->size()==1,"genuine encrypted scoped binary flood and offline retention");
        const auto first=rec.id;
        expect(queue(group,sizeof(group))&&a->transfer(*b)&&repo->size()==1&&repo->next(resolve,rec,slot)&&rec.id==first,"upstream duplicate suppression keeps one binary record");
        const uint8_t unscoped[]{54,1};scope.select(unscoped,2,9);group[7]=0x43;
        const bool q2=queue(group,sizeof(group));pkt=a->pool.getOutboundByIdx(0);
        expect(q2&&pkt&&pkt->getRouteType()==ROUTE_TYPE_FLOOD&&a->transfer(*b)&&repo->size()==2,"explicit unscoped binary flood");
        group[2]=0;group[7]=0x44;
        const bool q3=queue(group,sizeof(group));pkt=a->pool.getOutboundByIdx(0);
        expect(q3&&pkt&&pkt->isRouteDirect()&&a->transfer(*b)&&repo->size()==3,"encrypted binary direct route ignores flood scope");
        group[7]=0x45;expect(queue(group,sizeof(group))&&a->transfer(*b,true)&&repo->size()==3,"corrupted binary MAC rejected");
        ChannelDetails wrong=ch;wrong.channel.secret[0]^=1;const bool changed=b->chat.setChannel(0,wrong);group[7]=0x46;
        expect(changed&&queue(group,sizeof(group))&&a->transfer(*b)&&repo->size()==3&&b->chat.setChannel(0,ch),"wrong channel key cannot retain binary data");
        uint8_t maximum[5+binary_payload_max]{62,0,0,1,2};maximum[sizeof(maximum)-1]=0x7e;
        expect(queue(maximum,sizeof(maximum))&&a->transfer(*b)&&repo->size()==4,"maximum encrypted binary payload delivered");
        // Binary receive has no text-inbox mutation, notification or ACK.
        expect(!b->inbox.size()&&!b->inbox.status().unread_count&&!b->inbox.status().new_messages&&b->pool.getOutboundTotal()==0&&!push.size(),"binary data isolated from text inbox, ACK and offline diagnostic queue");
        expect(b->chat.getNumRecvFlood()>=3&&b->chat.getNumRecvDirect()>=7,"upstream route RX counters reflect packet processing");
        expect(a->pool.getFreeCount()==32&&b->pool.getFreeCount()==32&&!a->pool.invalid_operations()&&!b->pool.invalid_operations()&&!a->radio.unexpected_tx&&!b->radio.unexpected_tx,"all normal fixture packets released without real RF");
        // Force one fake-radio start failure to verify Dispatcher ownership.
        const bool failure_queued=queue(raw,sizeof(raw));for(unsigned i=0;i<8&&a->pool.getOutboundTotal();++i){a->ms.now+=1000;a->chat.loop();}
        expect(failure_queued&&a->radio.unexpected_tx==1&&a->pool.getFreeCount()==32&&!a->pool.invalid_operations(),"failed fake-radio transmission releases pool slot");
        meshcore_port::crypto::wipe(&ai,sizeof(ai));meshcore_port::crypto::wipe(&bi,sizeof(bi));meshcore_port::crypto::wipe(&ch,sizeof(ch));meshcore_port::crypto::wipe(&wrong,sizeof(wrong));
        a->~MessageFixture();b->~MessageFixture();repo->~BinaryRepository();meshcore_port::crypto::wipe(am,sizeof(MessageFixture));meshcore_port::crypto::wipe(bm,sizeof(MessageFixture));meshcore_port::crypto::wipe(rm,sizeof(engine::BinaryRepository));heap_caps_free(am);heap_caps_free(bm);heap_caps_free(rm);return r;
    }

}
