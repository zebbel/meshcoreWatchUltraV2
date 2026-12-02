#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_reset_services(){
        AdvertResult r{};constexpr char t[]="RESET_TEST";
        auto expect=[&](bool ok,const char *label){if(ok){++r.passed;ESP_LOGI(t,"PASS: %s",label);}else{++r.failed;ESP_LOGE(t,"FAIL: %s",label);}};
        storage::ResetJournal j{0x12345678},decoded{};uint8_t raw[storage::reset_journal_size]{};
        const uint8_t exact[]={1,0x78,0x56,0x34,0x12};
        expect(storage::encode_reset_journal(j,raw,sizeof(raw))&&!std::memcmp(raw,exact,sizeof(raw))&&storage::decode_reset_journal(raw,sizeof(raw),decoded)&&decoded.card_serial==j.card_serial,"journal exact serial-bound encoding");
        raw[0]=2;expect(!storage::decode_reset_journal(raw,sizeof(raw),decoded)&&!storage::decode_reset_journal(exact,sizeof(exact)-1,decoded)&&!storage::encode_reset_journal(j,nullptr,sizeof(raw)),"journal version, length and pointer guards");
        // Isolated callbacks only: no files, NVS, BLE or PMU are touched.
        unsigned trace=0;bool pending=true;unsigned fail_at=0;
        auto step=[&](unsigned i){trace=trace*10+i;return i==fail_at?ESP_FAIL:ESP_OK;};
        auto recover=[&](){trace=0;return storage::recover_reset(j,
            [&](uint32_t serial){return serial==j.card_serial?step(1):ESP_ERR_INVALID_STATE;},[&](){return step(2);},
            [&](uint32_t serial){return serial==j.card_serial?step(3):ESP_ERR_INVALID_STATE;},[&](){return step(4);},[&](){return step(5);},
            [&](){auto e=step(6);if(e==ESP_OK)pending=false;return e;});};
        bool failure_order=true;unsigned expected=0;
        for(unsigned i=1;i<=6;++i){fail_at=i;expected=expected*10+i;pending=true;failure_order=failure_order&&recover()==ESP_FAIL&&trace==expected&&pending;}
        expect(failure_order,"each interrupted step preserves journal and stops later operations");
        fail_at=0;expect(recover()==ESP_OK&&trace==123456&&!pending,"restartable recovery checks card, bonds, files, prefs and identity before clearing marker");
        unsigned calls=0;auto remove=[&](const char *name){++calls;return std::strcmp(name,"contacts.bin")?ESP_OK:ESP_FAIL;};
        expect(storage::erase_owned_files(remove,"settings.bin","contacts.bin","channels.bin")==ESP_FAIL&&calls==2,"owned-file erase stops at first failure");
        calls=0;expect(storage::erase_owned_files([&](const char *){++calls;return ESP_OK;},"settings.bin","contacts.bin","channels.bin")==ESP_OK&&calls==3,"owned-file erase visits only explicit paths");
        using namespace hardware::bluetooth;
        BondLedger ledger,restored;BondPeer peer{0,{1,2,3,4,5,6}},other{1,{1,2,3,4,5,6}};
        expect(ledger.add(peer)&&ledger.add(peer)&&ledger.count==1&&ledger.add(other)&&ledger.count==2&&ledger.contains(other),"bond identity includes address type; duplicate enrollment is idempotent");
        expect(!ledger.add({3,{1,2,3,4,5,6}})&&!ledger.add({})&&ledger.count==2,"invalid or ambiguous bond identity rejected");
        uint8_t bonds[bond_ledger_size]{};
        expect(encode_bond_ledger(ledger,bonds,sizeof(bonds))&&decode_bond_ledger(bonds,sizeof(bonds),restored)&&restored.count==2&&restored.contains(peer)&&restored.contains(other),"bond ledger exact persistent codec");
        std::memcpy(bonds+9,bonds+2,7);expect(!decode_bond_ledger(bonds,sizeof(bonds),restored)&&!decode_bond_ledger(bonds,sizeof(bonds)-1,restored),"duplicate or truncated bond ledger rejected");
        BondLedger full;bool filled=true;for(size_t i=0;i<bond_capacity;++i){BondPeer p{0,{1,2,3,4,5,uint8_t(i)}};filled=filled&&full.add(p);}
        expect(filled&&full.count==bond_capacity&&!full.add({1,{1,2,3,4,5,6}})&&full.contains(peer),"bond ledger bounded; no ownership eviction");
        expect(exclusive_scope(next_scope("","MeshCoreCompanion"),"MeshCoreCompanion")&&!exclusive_scope(next_scope("MeshCoreCompanion","OtherService"),"MeshCoreCompanion")&&!exclusive_scope(next_scope(shared_scope,"MeshCoreCompanion"),"MeshCoreCompanion"),"shared service scope never reclassified exclusive");
        AdvertFixtureRng rng(0x75),old_rng(0x36);mesh::LocalIdentity previous(&old_rng),candidate;
        unsigned commits=0;auto commit=[&](const uint8_t *key){++commits;candidate.readFrom(key,64);return ESP_OK;};
        const auto generated=storage::generate_reset_identity(rng,previous.pub_key,commit);
        expect(generated==ESP_OK&&commits==1&&!candidate.matches(previous),"genuine isolated identity regeneration with distinct public key");
        uint8_t sign[64]{},msg[]{1,2,3};if(generated==ESP_OK)candidate.sign(sign,msg,sizeof(msg));
        expect(generated==ESP_OK&&candidate.verify(sign,msg,sizeof(msg)),"regenerated identity signs and verifies");
        AdvertFixtureRng fail_rng(0x53);commits=0;expect(storage::generate_reset_identity(fail_rng,nullptr,[&](const uint8_t *){++commits;return ESP_FAIL;})==ESP_FAIL&&commits==1,"identity commit failure propagated without activation");
        meshcore_port::crypto::wipe(&previous,sizeof(previous));meshcore_port::crypto::wipe(&candidate,sizeof(candidate));meshcore_port::crypto::wipe(sign,sizeof(sign));
        uint8_t reg=0xa4;unsigned writes=0;auto read=[&](uint8_t address,uint8_t *p,size_t n){if(address!=0x10||n!=1)return ESP_ERR_INVALID_ARG;*p=reg;return ESP_OK;};
        auto write=[&](uint8_t address,uint8_t value){if(address!=0x10)return ESP_ERR_INVALID_ARG;reg=value;++writes;return ESP_OK;};
        expect(hardware::axp2101::detail::request_power_off(read,write)==ESP_OK&&reg==0xa5&&writes==1&&hardware::axp2101::detail::request_power_off([](uint8_t,uint8_t *,size_t){return ESP_FAIL;},write)==ESP_FAIL&&writes==1,"AXP2101 soft-off bit preserves other bits; read failure prevents write");
        cli::Context ctx{NodeSettings{}};unsigned invoked=0;ctx.user=&invoked;ctx.power_off=[](void *p){++*static_cast<unsigned*>(p);return ESP_OK;};char reply[64]{};
        cli::run(ctx,"shutdown",reply,sizeof(reply));const bool local=!std::strcmp(reply,"OK")&&invoked==1;ctx.remote=true;cli::run(ctx,"poweroff",reply,sizeof(reply));
        expect(local&&!std::strcmp(reply,"Error: restricted")&&invoked==1,"shutdown CLI local only; remote lifecycle denied");
        return r;
    }

}
