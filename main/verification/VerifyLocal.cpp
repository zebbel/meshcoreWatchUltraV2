#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_local_services(){
        AdvertResult r{};constexpr char t[]="LOCAL_TEST";
        auto expect=[&](bool ok,const char *label){if(ok){++r.passed;ESP_LOGI(t,"PASS: %s",label);}else{++r.failed;ESP_LOGE(t,"FAIL: %s",label);}};
        using Session=companion::SigningSession;using R=Session::Result;
        static bool wiped=false;
        auto allocate=[](size_t n)->uint8_t*{auto *p=static_cast<uint8_t*>(heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));if(p)std::memset(p,0xa5,n);return p;};
        auto release=[](uint8_t *p){wiped=true;for(size_t i=0;i<Session::capacity;++i)wiped=wiped&&p[i]==0;heap_caps_free(p);};
        Session session;uint8_t data[]{1,0,2},signature[64]{};
        expect(session.append(1,0,data,sizeof(data))==R::inactive,"signing requires active session");
        const bool begun=session.start(1,0,allocate,release)==R::ok;
        expect(begun&&session.append(1,1,data,sizeof(data))==R::ok&&session.append(1,2,data,Session::capacity)==R::full&&session.deadline()<0&&wiped,"signing overflow cancels and wipes PSRAM buffer");
        AdvertFixtureRng rng(0x35);mesh::LocalIdentity identity(&rng);
        static const mesh::LocalIdentity *signing_identity=nullptr;signing_identity=&identity;
        auto sign=[](const uint8_t *p,size_t n,uint8_t *out){if(!signing_identity)return false;signing_identity->sign(out,p,int(n));return true;};
        const bool rejected=session.finish(1,3,sign,signature)==R::inactive;
        const bool restarted=session.start(1,3,allocate,release)==R::ok&&session.append(1,3,data,sizeof(data))==R::ok;
        expect(rejected&&restarted&&session.finish(1,3,sign,signature)==R::ok&&identity.verify(signature,data,sizeof(data))&&wiped,"overflow cannot sign prefix; fresh Ed25519 signature and full buffer wipe");
        expect(session.finish(1,4,sign,signature)==R::inactive,"completed signature cannot be replayed");
        const bool again=session.start(2,5,allocate,release)==R::ok;
        expect(again&&session.append(3,6,data,sizeof(data))==R::inactive&&wiped,"generation change clears signing state");
        const bool timed=session.start(3,7,allocate,release)==R::ok;session.expire(3,7+Session::timeout_us);
        expect(timed&&session.deadline()<0&&wiped,"signing inactivity timeout wipes buffer");
        const bool active=session.start(4,8,allocate,release)==R::ok;
        expect(active&&session.start(4,9,[](size_t)->uint8_t*{return nullptr;},release)==R::full&&session.deadline()<0&&wiped,"replacement allocation failure clears previous signing data");
        // Identity round trip in RAM only; never export the live identity or write NVS.
        uint8_t raw[96]{};mesh::LocalIdentity imported;
        bool serialized=identity.writeTo(raw,64)==64;bool valid=serialized&&mesh::LocalIdentity::validatePrivateKey(raw);
        if(!valid){for(unsigned i=0;i<32&&!valid;++i){identity=mesh::LocalIdentity(&rng);serialized=identity.writeTo(raw,64)==64;valid=serialized&&mesh::LocalIdentity::validatePrivateKey(raw);}}
        if(valid)imported.readFrom(raw,64);
        expect(valid&&imported.matches(identity)&&imported.writeTo(raw,sizeof(raw))==sizeof(raw),"isolated private-key validation, public derivation and 96-byte record");
        signing_identity=nullptr;meshcore_port::crypto::wipe(raw,sizeof(raw));meshcore_port::crypto::wipe(signature,sizeof(signature));meshcore_port::crypto::wipe(&identity,sizeof(identity));meshcore_port::crypto::wipe(&imported,sizeof(imported));
        storage::DevicePreferences prefs{123456,-12},decoded{};uint8_t record[storage::device_preferences_size]{};
        expect(storage::encode_device_preferences(prefs,record,sizeof(record))&&storage::decode_device_preferences(record,sizeof(record),decoded)&&decoded.pin==prefs.pin&&decoded.timezone==prefs.timezone,"PIN/timezone NVS codec exact round trip");
        expect(!storage::encode_device_preferences({99999,0},record,sizeof(record))&&!storage::encode_device_preferences({0,15},record,sizeof(record))&&!storage::decode_device_preferences(record,sizeof(record)-1,decoded),"preference validation and truncated record guard");
        record[0]=2;expect(!storage::decode_device_preferences(record,sizeof(record),decoded),"unknown preference record version rejected");
        meshcore_port::crypto::wipe(record,sizeof(record));meshcore_port::crypto::wipe(&prefs,sizeof(prefs));meshcore_port::crypto::wipe(&decoded,sizeof(decoded));
        NodeSettings changed{};cli::Context context{NodeSettings{}};context.user=&changed;context.apply=[](void *p,const NodeSettings &s){*static_cast<NodeSettings*>(p)=s;return ESP_OK;};
        char reply[161]{};auto run=[&](const char *cmd){cli::run(context,cmd,reply,sizeof(reply));return reply;};
        expect(!std::strcmp(run("12|get name"),"12|> MeshCore Watch")&&!cli::safe_input("get\nname",8),"CLI prefix reflection and control-character rejection");
        expect(!std::strcmp(run("set radio 869.618,62.5,8,8"),"OK")&&changed.radio.frequency_hz==869618000&&changed.radio.bandwidth_hz==62500&&std::strcmp(run("set radio nan,62.5,8,8"),"OK"),"strict native radio argument parsing");
        context.remote=true;context.timezone=-1;
        expect(!std::strcmp(run("set name Remote"),"OK")&&!std::strcmp(changed.node_name,"Remote")&&!std::strcmp(run("get tz.offset"),"> -1"),"authorized remote ordinary setting and read configuration");
        bool restricted=true;for(auto cmd:{"set pin 123456","set radio 869.618,62.5,8,8","reboot","shutdown","set tz.offset 1","get prv.key","reset"})restricted=restricted&&!std::strcmp(run(cmd),"Error: restricted");
        expect(restricted,"remote credential, radio and lifecycle operations forbidden");
        unsigned trace=0;bool frozen=false;auto freeze=[&](){trace=trace*10+1;frozen=true;return true;};auto unfreeze=[&](){trace=trace*10+4;frozen=false;};auto irq=[](){return false;};auto stop=[&](){trace=trace*10+3;return ESP_OK;};
        expect(lifecycle::prepare(false,freeze,[](){return ESP_OK;},irq,stop,unfreeze)==ESP_ERR_INVALID_STATE&&!trace&&!frozen&&lifecycle::prepare(true,freeze,[&](){trace=trace*10+2;return ESP_FAIL;},irq,stop,unfreeze)==ESP_FAIL&&trace==124&&!frozen,"lifecycle rejects busy and unfreezes on storage failure before radio stop");
        trace=0;expect(lifecycle::prepare(true,freeze,[&](){trace=trace*10+2;return ESP_OK;},irq,stop,unfreeze)==ESP_OK&&trace==123&&frozen,"lifecycle freeze, flush and radio-stop order");
        return r;
    }

}
