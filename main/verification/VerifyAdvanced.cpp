#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_advanced(){
        AdvertResult result{};constexpr char t[]="ADVANCED_TEST";
        auto expect=[&](bool ok,const char *label){if(ok){++result.passed;ESP_LOGI(t,"PASS: %s",label);}else{++result.failed;ESP_LOGE(t,"FAIL: %s",label);}};
        void *am=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        void *bm=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        void *cm=heap_caps_malloc(sizeof(engine::SignedAdvertCache),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(am&&bm&&cm,"isolated upstream engines and signed advertisement cache in PSRAM");
        if(!am||!bm||!cm){if(am)heap_caps_free(am);if(bm)heap_caps_free(bm);if(cm)heap_caps_free(cm);return result;}
        auto *a=new(am) MessageFixture{};auto *b=new(bm) MessageFixture{};auto *cache=new(cm) engine::SignedAdvertCache{};
        AdvertFixtureRng ar(0x35),br(0x95);mesh::LocalIdentity ai(&ar),bi(&br);
        a->chat.self_id=ai;b->chat.self_id=bi;a->chat.begin();b->chat.begin();a->chat.advanced_mode=b->chat.advanced_mode=true;
        expect(a->chat.add_peer(bi)&&b->chat.add_peer(ai),"isolated mutually known remote peer");
        auto request=[&](uint8_t command,uint8_t request_type,bool flood){
            auto *peer=a->chat.lookupContactByPubKey(bi.pub_key,32);if(!peer)return false;
            peer->out_path_len=flood?OUT_PATH_UNKNOWN:0;
            uint32_t tag_value=0,timeout=0;
            if(a->chat.sendRequest(*peer,request_type,tag_value,timeout)==MSG_SEND_FAILED)return false;
            auto &pending=a->chat.advanced_pending;pending.clear();pending.command=command;pending.session=9;pending.tag=tag_value;
            pending.deadline=int64_t(a->ms.now)*1000+int64_t(timeout)*1000;std::memcpy(pending.key,bi.pub_key,32);a->chat.advanced_reply={};
            return a->transfer(*b)&&b->transfer(*a);
        };
        expect(request(27,1,false)&&a->chat.advanced_reply.bytes[0]==0x87&&a->chat.advanced_reply.bytes[8]==1&&a->chat.advanced_reply.bytes[9]==0x42,"encrypted status request and matching response");
        vTaskDelay(2);
        expect(request(39,3,false)&&a->chat.advanced_reply.bytes[0]==0x8b&&a->chat.advanced_reply.bytes[8]==3,"encrypted telemetry request and matching response");
        expect(request(50,5,false)&&a->chat.advanced_reply.bytes[0]==0x8c&&a->chat.advanced_reply.bytes[6]==5,"encrypted binary request and response tag");
        expect(request(52,3,true)&&a->chat.advanced_reply.bytes[0]==0x8d&&a->chat.advanced_reply.bytes[8]==0&&a->chat.advanced_reply.bytes[9]==0,"flood discovery response returns both paths without reciprocal transmission");
        vTaskDelay(2);
        // A simulated remote repeater returns a server timestamp for login,
        // and echoes the request tag for a known-peer anonymous request.
        auto *remote=a->chat.lookupContactByPubKey(bi.pub_key,32);
        uint32_t timeout=0,anon_tag=0;bool login_ok=false,anon_ok=false;
        if(remote){
            remote->out_path_len=0;remote->type=ADV_TYPE_REPEATER;
            if(a->chat.sendLogin(*remote,"test",timeout)!=MSG_SEND_FAILED){
                auto &pending=a->chat.advanced_pending;pending.clear();pending.command=26;pending.session=9;pending.deadline=int64_t(a->ms.now)*1000+int64_t(timeout)*1000;std::memcpy(pending.key,bi.pub_key,32);a->chat.advanced_reply={};
                login_ok=a->transfer(*b)&&b->pool.getOutboundTotal()==1&&b->pool.getOutboundCount(b->ms.now)==0&&b->transfer(*a)&&a->chat.advanced_reply.length==14&&a->chat.advanced_reply.bytes[0]==0x85&&a->chat.advanced_reply.bytes[12]==3;
            }
            const uint8_t anon_req[]{7,1};
            if(a->chat.sendAnonReq(*remote,anon_req,sizeof(anon_req),anon_tag,timeout)!=MSG_SEND_FAILED){
                auto &pending=a->chat.advanced_pending;pending.clear();pending.command=57;pending.session=9;pending.tag=anon_tag;pending.deadline=int64_t(a->ms.now)*1000+int64_t(timeout)*1000;std::memcpy(pending.key,bi.pub_key,32);a->chat.advanced_reply={};
                anon_ok=a->transfer(*b)&&b->pool.getOutboundTotal()==1&&b->pool.getOutboundCount(b->ms.now)==0&&b->transfer(*a)&&a->chat.advanced_reply.bytes[0]==0x8c&&a->chat.advanced_reply.bytes[6]==7;
            }
        }
        expect(login_ok,"encrypted anonymous login and permissions response");
        expect(anon_ok,"encrypted known-peer anonymous request and tagged response");
        vTaskDelay(2);
        engine::AdvancedPending pending{};pending.command=27;pending.tag=123;pending.deadline=2000;std::memcpy(pending.key,bi.pub_key,32);
        pending.packet=&pending;expect(!pending.matches(bi.pub_key,123,1000),"queued but not transmitted request cannot accept response");pending.packet=nullptr;
        expect(pending.matches(bi.pub_key,123,1999)&&!pending.matches(ai.pub_key,123,1999)&&!pending.matches(bi.pub_key,124,1999)&&!pending.matches(bi.pub_key,123,2000),"full peer, tag and monotonic deadline matching");
        AdvancedFrame f{};const uint8_t login[16]{1,2,3,4,0,1,1,3,5,6,7,8,2};
        expect(engine::encode_advanced_peer(26,9,bi.pub_key,login,sizeof(login),f)&&f.length==14&&f.bytes[0]==0x85&&f.bytes[1]==1&&f.bytes[12]==3&&f.bytes[13]==2,"modern login permissions and firmware level layout");
        const uint8_t legacy[]{1,2,3,4,'O','K'},failed_login[]{1,2,3,4,1};
        expect(engine::encode_advanced_peer(26,9,bi.pub_key,legacy,sizeof(legacy),f)&&f.length==8&&f.bytes[0]==0x85&&engine::encode_advanced_peer(26,9,bi.pub_key,failed_login,sizeof(failed_login),f)&&f.bytes[0]==0x86&&!engine::encode_advanced_peer(26,9,bi.pub_key,login,6,f),"legacy login, failure and short modern reply handling");
        engine::AdvancedConnection c{};c.interval_ms=16000;c.touch(1000);
        expect(c.ping==16001000&&c.expires==40001000&&!c.ack,"monotonic keepalive interval and expiry");
        const uint8_t hashes[]{1,2,3,4},snrs[]{4,8};
        expect(engine::encode_advanced_trace(9,123,456,1,hashes,4,snrs,2,-12,f)&&f.length==19&&f.bytes[0]==0x89&&f.bytes[18]==244&&!engine::encode_advanced_trace(9,123,456,1,hashes,4,snrs,1,-12,f),"trace layout and malformed hop count rejection");
        // Real original signed advertisement payload; cache only a normalized route envelope.
        auto *packet=b->chat.createSelfAdvert("Advanced fixture");uint8_t raw[200]{},copy[200]{};size_t bytes=0;
        if(packet){packet->header=uint8_t((PAYLOAD_TYPE_ADVERT<<PH_TYPE_SHIFT)|ROUTE_TYPE_FLOOD);packet->path_len=0;bytes=packet->writeTo(raw);b->pool.free(packet);}
        expect(bytes&&cache->put(bi.pub_key,1,raw,bytes)&&cache->get(bi.pub_key,copy,sizeof(copy))==bytes&&!std::memcmp(raw,copy,bytes)&&!cache->get(ai.pub_key,copy,sizeof(copy))&&!cache->put(bi.pub_key,0,raw,bytes),"original signed advertisement round trip, full key and replay guard");
        bool filled=true;for(unsigned i=0;i<128;++i){uint8_t k[32]{0xee,uint8_t(i)};filled=cache->put(k,2,raw,bytes)&&filled;}
        expect(filled&&!cache->get(bi.pub_key,copy,sizeof(copy)),"bounded signed advertisement cache eviction");
        const bool released=a->radio.unexpected_tx==0&&b->radio.unexpected_tx==0&&a->pool.getFreeCount()==32&&b->pool.getFreeCount()==32&&a->pool.invalid_operations()==0&&b->pool.invalid_operations()==0;
        if(!released)ESP_LOGE(t,"ownership diagnostics: unexpected_tx=%u/%u free=%d/%d outbound=%d/%d",a->radio.unexpected_tx,b->radio.unexpected_tx,a->pool.getFreeCount(),b->pool.getFreeCount(),a->pool.getOutboundTotal(),b->pool.getOutboundTotal());
        expect(released,"all packets released without real RF");
        meshcore_port::crypto::wipe(&ai,sizeof(ai));meshcore_port::crypto::wipe(&bi,sizeof(bi));a->~MessageFixture();b->~MessageFixture();cache->~SignedAdvertCache();
        meshcore_port::crypto::wipe(am,sizeof(MessageFixture));meshcore_port::crypto::wipe(bm,sizeof(MessageFixture));heap_caps_free(am);heap_caps_free(bm);heap_caps_free(cm);return result;
    }

}
