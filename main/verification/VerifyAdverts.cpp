#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_signed_adverts(){
        constexpr char advert_tag[]="ADVERT_TEST";
        AdvertResult result{};
        auto expect=[&](bool ok,const char *label){
            if(ok){++result.passed;ESP_LOGI(advert_tag,"PASS: %s",label);}
            else{++result.failed;ESP_LOGE(advert_tag,"FAIL: %s",label);}
        };
        void *memory=heap_caps_malloc(sizeof(AdvertFixture),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        expect(memory!=nullptr,"isolated upstream engine, packet pool and path cache allocated in PSRAM");
        if(!memory)return result;
        auto *f=new(memory) AdvertFixture{};
        auto &chat=f->chat;
        // Deterministic test identities; never use the live device key or send RF.
        AdvertFixtureRng a_rng(0x30),b_rng(0x60),c_rng(0x90),local_rng(0xc0);
        mesh::LocalIdentity a(&a_rng),b(&b_rng),c(&c_rng),local(&local_rng);
        chat.self_id=local;chat.begin();
        auto inject=[&](const mesh::LocalIdentity &peer,uint32_t ts,uint8_t type,const char *name,uint8_t hops=0,bool corrupt=false,bool position=false){
            return chat.inject_advert(peer,ts,type,name,hops,corrupt,position);
        };
        auto lookup=[&](const mesh::LocalIdentity &peer){return chat.lookupContactByPubKey(peer.pub_key,32);};
        auto unchanged=[&](unsigned before){return chat.discoveries==before;};
        expect(inject(a,101,ADV_TYPE_CHAT,"Fixture A") && chat.manual==1 && chat.getNumContacts()==0,
            "valid signed zero-hop advert discovered in manual mode without saving");
        unsigned before=chat.discoveries;
        expect(inject(a,101,ADV_TYPE_CHAT,"Fixture A") && unchanged(before) && f->tables.getNumDirectDups()>0,
            "identical packet rejected by upstream duplicate table");
        expect(inject(a,102,ADV_TYPE_CHAT,"Forged",0,true) && unchanged(before) && chat.getNumContacts()==0,
            "corrupted signature rejected without contact or discovery mutation");
        expect(inject(local,103,ADV_TYPE_CHAT,"Fixture Self") && unchanged(before),"own signed advertisement ignored");
        chat.auto_add=true;
        expect(inject(a,104,ADV_TYPE_CHAT,"Fixture A") && chat.stored==1 && chat.getNumContacts()==1 && lookup(a),
            "auto-add saves authenticated peer in upstream database");
        before=chat.discoveries;
        expect(inject(a,103,ADV_TYPE_CHAT,"Replay with different payload") && unchanged(before) && lookup(a) && lookup(a)->last_advert_timestamp==104,
            "older signed advert with different payload rejected as known-contact replay");
        if(auto *contact=lookup(a)){contact->flags=1;contact->out_path_len=1;contact->out_path[0]=0x55;}
        expect(inject(a,105,ADV_TYPE_CHAT,"Updated A",1,false,true) && chat.getNumContacts()==1 && lookup(a) &&
            std::strcmp(lookup(a)->name,"Updated A")==0 && lookup(a)->last_advert_timestamp==105 &&
            lookup(a)->gps_lat==51250000 && lookup(a)->gps_lon==-7500000 && lookup(a)->flags==1 &&
            lookup(a)->out_path_len==1 && lookup(a)->out_path[0]==0x55,"newer signed advert updates contact and preserves favourite/outgoing path");
        AdvertPath path{};
        expect(f->cache.get(a.pub_key,path) && path.advert_timestamp==105 && path.received_utc==2000 && path.path_len==1 && path.path[0]==0x20 &&
            path.rssi_dbm==-90.f && path.snr_db==5.f,"incoming flood path and local reception metadata cached separately");
        chat.auto_add=false;chat.allowed_types=1u<<ADV_TYPE_CHAT;
        before=chat.manual;
        expect(inject(b,201,ADV_TYPE_REPEATER,"Fixture B") && chat.manual==before+1 && chat.getNumContacts()==1 && !lookup(b),
            "type filter reports repeater without automatic addition");
        chat.allowed_types|=1u<<ADV_TYPE_REPEATER;chat.max_hops=2;
        before=chat.manual;
        expect(inject(b,202,ADV_TYPE_REPEATER,"Fixture B",2) && chat.manual==before+1 && chat.getNumContacts()==1 && !lookup(b),
            "hop limit prevents saving two-hop advert (max_hops=2)");
        expect(inject(b,203,ADV_TYPE_REPEATER,"Fixture B",1) && chat.getNumContacts()==2 && lookup(b),
            "one-hop repeater admitted when type and hop policy permit");
        // Fill remaining slots using synthetic public-key records, NOT hundreds
        // of expensive signatures. Actual incoming full-table checks are signed.
        bool filled=true;uint8_t favourite[32]{},oldest[32]{};
        for(size_t i=0;i<storage_config::max_contacts-2;++i){
            ContactInfo entry{};entry.id.pub_key[0]=0xfa;entry.id.pub_key[1]=uint8_t(i);entry.id.pub_key[2]=uint8_t(i>>8);
            entry.id.pub_key[31]=0xa5;entry.type=ADV_TYPE_CHAT;entry.out_path_len=0xff;std::strcpy(entry.name,"Fixture filler");
            entry.lastmod=uint32_t(i+1);entry.flags=i==0?1:0;entry.shared_secret_valid=false;
            if(i==0)std::memcpy(favourite,entry.id.pub_key,32);
            if(i==1)std::memcpy(oldest,entry.id.pub_key,32);
            if(chat.lookupContactByPubKey(entry.id.pub_key,32)||!chat.addContact(entry)){filled=false;break;}
        }
        expect(filled && chat.getNumContacts()==static_cast<int>(storage_config::max_contacts),"upstream database fills all 400 persistent contact slots");
        chat.auto_add=true;chat.max_hops=0;
        before=chat.full;
        expect(inject(c,301,ADV_TYPE_CHAT,"Fixture C") && chat.full==before+1 && !lookup(c) &&
            chat.getNumContacts()==static_cast<int>(storage_config::max_contacts),"full table reports discovery/full without overwriting");
        chat.overwrite=true;
        expect(inject(c,302,ADV_TYPE_CHAT,"Fixture C") && chat.replaced==1 && !std::memcmp(chat.replaced_key,oldest,32) &&
            !chat.lookupContactByPubKey(oldest,32) && chat.lookupContactByPubKey(favourite,32) && lookup(c) &&
            chat.getNumContacts()==static_cast<int>(storage_config::max_contacts),"overwrite replaces oldest non-favourite and preserves favourite");
        expect(f->radio.unexpected_tx==0 && f->pool.getFreeCount()==static_cast<int>(meshcore::engine::PacketPool::capacity) &&
            f->pool.invalid_operations()==0 && f->pool.getOutboundTotal()==0,"all packets released; no forwarding or transmission attempted");
        // Wipe only fixture identities and temporary test memory, never live state.
        meshcore_port::crypto::wipe(&a,sizeof(a));meshcore_port::crypto::wipe(&b,sizeof(b));
        meshcore_port::crypto::wipe(&c,sizeof(c));meshcore_port::crypto::wipe(&local,sizeof(local));
        f->~AdvertFixture();meshcore_port::crypto::wipe(memory,sizeof(AdvertFixture));heap_caps_free(memory);
        return result;
    }
}
