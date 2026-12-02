#include "PacketFixtures.h"
namespace watch_verification {
    bool run_integration_verification();
    bool run_live_integration_verification();
    bool run_stability_verification();
    static AdvertResult verify_protocol_core(){
        AdvertResult result{};constexpr char t[]="PROTOCOL_TEST";
        auto expect=[&](bool ok,const char *label){if(ok){++result.passed;ESP_LOGI(t,"PASS: %s",label);}else{++result.failed;ESP_LOGE(t,"FAIL: %s",label);}};
        NodeSettings settings{};uint8_t out[258]{};
        unsigned commands=0;bool lengths=true;
        for(unsigned id=0;id<256;++id){
            if(!companion::known_command(uint8_t(id)))continue;
            ++commands;bool accepted=false;
            for(size_t n=1;n<=258;++n)accepted|=companion::valid_command_length(uint8_t(id),n);
            lengths&=accepted&&!companion::valid_command_length(uint8_t(id),0)&&!companion::valid_command_length(uint8_t(id),259);
        }
        expect(commands==59&&lengths,"all 59 defined IDs have bounded accepted lengths");
        expect(companion::device_info(companion::advertised_protocol,settings,123456,"Dec  2 2026","LilyGO T-Watch Ultra",companion::firmware_identification,out,sizeof(out))==82&&out[0]==13&&out[1]==14&&out[2]==200&&out[3]==40&&out[4]==0x40&&out[5]==0xe2&&out[6]==1&&!out[7]&&!out[19]&&!out[59]&&!out[79]&&!out[80]&&!out[81]&&!std::strcmp(reinterpret_cast<const char*>(out+60),companion::firmware_identification),"permanent v14 device information, firmware identity and little-endian PIN");
        settings.path_hash_mode=2;settings.repeating=true;
        expect(companion::device_info(companion::advertised_protocol,settings,0,"date","name","version",out,82)==82&&out[80]==0&&out[81]==2&&!companion::device_info(companion::advertised_protocol,settings,0,"date","name","version",out,81),"companion-only repeat flag, hash mode and capacity guard");
        expect(companion::device_info(7,settings,0,"date","name","version",out,80)==80&&out[1]==7,"legacy device information length");
        expect(companion::valid_command_length(14,9)&&companion::valid_command_length(14,13)&&!companion::valid_command_length(14,10)&&!companion::valid_command_length(63,47)&&companion::valid_command_length(63,48),"optional fields accepted only at complete boundaries");
        telemetry::Sample sample{};sample.battery_mv=3700;sample.temperature_valid=true;sample.temperature_c=-5.5f;
        sample.position_valid=sample.altitude_valid=true;sample.latitude_e6=1000000;sample.longitude_e6=-2000000;sample.altitude_mm=123450;
        const uint8_t expected[]{1,116,1,0x72,1,103,0xff,0xc9,1,136,0,0x27,0x10,0xff,0xb1,0xe0,0,0x30,0x39};
        expect(telemetry::encode(sample,7,out,19)==19&&!std::memcmp(out,expected,19)&&!telemetry::encode(sample,7,out,18),"Cayenne LPP voltage, signed temperature and GPS exact bytes");
        settings={};expect(!telemetry::permissions(settings,0xff,0),"default telemetry denied");
        settings.telemetry_modes=0x15;settings.share_position=true;
        expect(telemetry::permissions(settings,0x0e,0)==7&&!telemetry::permissions(settings,0x0c,0)&&telemetry::permissions(settings,0x0e,0xfe)==1,"contact flags, mandatory base permission and inverse mask");
        settings.telemetry_modes=0x2a;settings.share_position=false;
        expect(telemetry::permissions(settings,0,0)==5,"location sharing disabled overrides remote permission");
        auto invalid=sample;invalid.altitude_valid=false;invalid.temperature_valid=false;invalid.battery_mv=0;
        expect(!telemetry::encode(invalid,7,out,sizeof(out)),"unavailable samples omitted, no synthetic altitude");
        expect(!engine::receive_delay(0,0,1000)&&!engine::receive_delay(1000,0,1000)&&engine::receive_delay(10000,0,1000)>50&&engine::receive_delay(UINT32_MAX,0,UINT32_MAX)==32000,"bounded upstream receive delay formula");
        void *am=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        void *bm=heap_caps_malloc(sizeof(MessageFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(am&&bm,"isolated upstream telemetry engines in PSRAM");
        if(!am||!bm){if(am)heap_caps_free(am);if(bm)heap_caps_free(bm);return result;}
        auto *a=new(am) MessageFixture{};auto *b=new(bm) MessageFixture{};
        AdvertFixtureRng ar(0x35),br(0x95);mesh::LocalIdentity ai(&ar),bi(&br);
        a->chat.self_id=ai;b->chat.self_id=bi;a->chat.begin();b->chat.begin();a->chat.advanced_mode=b->chat.advanced_mode=true;
        const bool peers=a->chat.add_peer(bi)&&b->chat.add_peer(ai);
        expect(peers,"mutual isolated contacts");
        b->chat.telemetry_settings=&settings;b->chat.telemetry_sample=sample;
        auto request=[&](uint8_t cmd,uint8_t mask,bool flood,bool corrupt){
            auto *peer=a->chat.lookupContactByPubKey(bi.pub_key,32);if(!peer)return false;
            peer->out_path_len=flood?OUT_PATH_UNKNOWN:0;
            const uint8_t req[]{3,mask,0,0,0};uint32_t stamp=0,timeout=0;
            if(a->chat.sendRequest(*peer,req,sizeof(req),stamp,timeout)==MSG_SEND_FAILED)return false;
            auto &pending=a->chat.advanced_pending;pending.clear();pending.command=cmd;pending.session=9;pending.tag=stamp;
            pending.deadline=int64_t(a->ms.now)*1000+int64_t(timeout)*1000;std::memcpy(pending.key,bi.pub_key,32);a->chat.advanced_reply={};
            return a->transfer(*b,corrupt);
        };
        settings={};expect(request(39,0,false,false)&&b->pool.getOutboundTotal()==0&&b->chat.telemetry_reads==0,"encrypted denied request never samples sensors");
        settings.telemetry_modes=0x2a;settings.share_position=true;
        expect(request(39,0,false,false)&&b->transfer(*a)&&a->chat.advanced_reply.bytes[0]==0x8b&&a->chat.advanced_reply.length>=27&&!std::memcmp(a->chat.advanced_reply.bytes+8,expected,19),"encrypted direct telemetry response, matching tag and LPP");
        expect(request(39,1,false,false)&&b->pool.getOutboundTotal()==0&&b->chat.telemetry_reads==1,"encrypted inverse mask denies base before sampling");
        expect(request(39,0,false,true)&&b->pool.getOutboundTotal()==0&&b->chat.telemetry_reads==1,"bad MAC cannot request telemetry");
        expect(request(52,0xfe,true,false)&&b->transfer(*a)&&a->chat.advanced_reply.bytes[0]==0x8d&&b->chat.telemetry_reads==2,"encrypted flood telemetry path discovery");
        // Metadata follows the individual pool slot across delayed RX and reuse.
        auto *p=a->pool.allocNew();auto *q=a->pool.allocNew();bool signal=false;
        if(p&&q){a->pool.record_signal(p,-110,-7);a->pool.queueInbound(p,100);a->pool.record_signal(q,-70,8);
            auto *received=a->pool.getNextInbound(100);auto value=a->pool.receive_signal(received);
            signal=received==p&&value.valid&&value.rssi==-110&&value.snr==-7&&a->pool.receive_signal(q).rssi==-70;
            a->pool.free(received);a->pool.free(q);auto *reuse=a->pool.allocNew();signal&=reuse&&!a->pool.receive_signal(reuse).valid;a->pool.free(reuse);
        }else{a->pool.free(p);a->pool.free(q);}
        expect(signal,"delayed RX retains per-packet signal; reused slot cleared");
        expect(a->pool.getFreeCount()==32&&b->pool.getFreeCount()==32&&!a->pool.invalid_operations()&&!b->pool.invalid_operations()&&!a->radio.unexpected_tx&&!b->radio.unexpected_tx,"all fixture packet slots recovered without RF");
        meshcore_port::crypto::wipe(&ai,sizeof(ai));meshcore_port::crypto::wipe(&bi,sizeof(bi));a->~MessageFixture();b->~MessageFixture();
        meshcore_port::crypto::wipe(am,sizeof(MessageFixture));meshcore_port::crypto::wipe(bm,sizeof(MessageFixture));heap_caps_free(am);heap_caps_free(bm);return result;
    }

    AdvertResult verify_protocol(){
        auto result=verify_protocol_core();
        // Independent INTEGRATION_TEST count; the existing runner must not
        // accept a partially executed or failed integration suite. Run after
        // the protocol fixture returns, so its stack and PSRAM are released.
        if(result.failed==0 && result.passed==20){
            if(!run_integration_verification()){
                ++result.failed;
                ESP_LOGE("LIVE_INTEGRATION_TEST","SKIPPED: Part 1 integration checks failed");
                ESP_LOGE("STABILITY_TEST","SKIPPED: Part 1 integration checks failed");
            }else if(!run_live_integration_verification()){
                ++result.failed;
                ESP_LOGE("STABILITY_TEST","SKIPPED: Part 2 integration checks failed");
            }else if(!run_stability_verification())++result.failed;
        }else{
            ESP_LOGE("INTEGRATION_TEST","SKIPPED: baseline protocol checks failed");
            ESP_LOGE("LIVE_INTEGRATION_TEST","SKIPPED: baseline protocol checks failed");
            ESP_LOGE("STABILITY_TEST","SKIPPED: baseline protocol checks failed");
        }
        return result;
    }
}
