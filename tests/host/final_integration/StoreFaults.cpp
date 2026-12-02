// Host-only link-time fault adapters for the real Store orchestration.
// NO actual SD/NVS access; record read/write bodies are deliberately mocked.
#include "MeshCoreStorage.h"
#include "LifecyclePreparation.h"
#include "ResetJournal.h"
#include "SD.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include <cassert>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
using namespace meshcore;
using namespace meshcore::storage;
namespace {
struct Faults {
    esp_err_t request=ESP_OK,session=ESP_OK,card=ESP_OK,load=ESP_OK,release=ESP_OK;
    bool keep_request=false,held=false,locked=false;
    uint8_t missing=0,fail_write=0,writes=0;
    uint32_t serial=123;
    unsigned requests=0,releases=0,sessions=0,loads=0,mkdirs=0;
    int64_t now=1000;
} f;
constexpr uint8_t all=settings_dirty|contacts_dirty|channels_dirty;
constexpr int64_t interval=int64_t(storage_config::write_interval_seconds)*1000000;
struct FakeDataset final: Dataset {
    unsigned resets=0;
    bool reset_dataset() override {++resets;return true;}
    size_t contact_count()const override{return 0;}
    bool read_contact(size_t,ContactRecord&)const override{return false;}
    bool write_contact(const ContactRecord&)override{return true;}
    bool erase_contact(const uint8_t*)override{return false;}
    bool read_channel(size_t,ChannelConfig&)const override{return false;}
    bool write_channel(size_t,const ChannelConfig*)override{return true;}
};
unsigned passed=0;
void check(bool ok,const char *label){if(!ok){std::fprintf(stderr,"FAIL: %s\n",label);std::abort();}++passed;std::printf("PASS: %s\n",label);}
void reset(){assert(!f.held&&!f.locked);f={};}
void tick(Store &s){f.now=s.deadline_us();assert(f.now>=0);s.service(f.now);}
}
// Even the real ensure_directory() call must not touch the filesystem.
extern "C" int __wrap_mkdir(const char *path,mode_t){assert(f.locked&&!std::strcmp(path,"/sdcard/meshCore"));++f.mkdirs;return 0;}
int64_t esp_timer_get_time(){return f.now;}
esp_err_t esp_vfs_fat_info(const char *,uint64_t *total,uint64_t *free){assert(f.locked);*total=4096;*free=2048;return ESP_OK;}
namespace hardware::sd {
esp_err_t request(const char *name){assert(!f.held&&!f.locked&&!std::strcmp(name,"MeshCoreStorage"));++f.requests;if(f.request==ESP_OK)f.held=true;return f.request;}
esp_err_t release(const char *){assert(f.held&&!f.locked);++f.releases;if(f.release==ESP_OK||!f.keep_request)f.held=false;return f.release;}
bool has_request(const char *){return f.held;}
Session::Session(const char *,uint32_t){assert(f.held&&!f.locked);++f.sessions;error_=f.session;if(error_==ESP_OK)locked_=f.locked=true;}
Session::~Session(){close();}
void Session::close(){if(locked_){assert(f.locked);locked_=f.locked=false;}}
esp_err_t get_card_info(CardInfo &info){assert(f.locked);info.serial=f.serial;return f.card;}
}
namespace meshcore::storage {
esp_err_t Store::load_files(uint8_t &missing){assert(f.locked);++f.loads;missing=f.missing;return f.load;}
static esp_err_t save(uint8_t bit){assert(f.locked);f.writes|=bit;return (f.fail_write&bit)?ESP_FAIL:ESP_OK;}
esp_err_t Store::save_settings()const{return save(settings_dirty);}
esp_err_t Store::save_contacts()const{return save(contacts_dirty);}
esp_err_t Store::save_channels()const{return save(channels_dirty);}
}
int main(){
    {
        reset();Store s;FakeDataset d;s.bind(d);f.request=ESP_ERR_TIMEOUT;
        check(s.load(f.now)==ESP_ERR_TIMEOUT&&!s.status().loaded&&!f.held&&!f.sessions&&!f.loads&&d.resets==2,"mount failure cannot publish loaded dataset or acquire session");
        f.request=ESP_OK;f.session=ESP_ERR_TIMEOUT;
        check(s.load(f.now)==ESP_ERR_TIMEOUT&&!s.status().loaded&&!f.held&&f.releases==1&&!f.loads,"session failure balances SD ownership without record read");
        f.session=ESP_OK;f.load=ESP_ERR_INVALID_SIZE;
        check(s.load(f.now)==ESP_ERR_INVALID_SIZE&&!s.status().loaded&&!s.status().card_known&&!f.held,"record-load failure leaves dataset unavailable");
        f.load=ESP_OK;f.release=ESP_ERR_TIMEOUT;f.keep_request=true;
        check(s.load(f.now)==ESP_ERR_TIMEOUT&&!s.status().loaded&&s.status().release_pending&&f.held,"load release failure cannot publish ready state");
        f.release=ESP_OK;tick(s);
        check(!s.status().release_pending&&!f.held&&!s.status().loaded&&s.deadline_us()<0,"release-only retry does not falsely mark dataset loaded");
        check(s.load(f.now)==ESP_OK&&s.status().loaded&&s.status().card_known&&s.status().dirty_files==0&&!f.held,"explicit reload after cleanup restores clean dataset");
    }
    {
        reset();Store s;FakeDataset d;s.bind(d);f.missing=all;
        check(s.load(f.now)==ESP_OK&&s.status().dirty_files==all&&s.deadline_us()==f.now+interval,"dirty files share first absolute batch deadline");
        s.service(s.deadline_us()-1);
        check(!f.writes&&!s.status().batches_attempted,"early service never writes files");
        f.request=ESP_ERR_TIMEOUT;tick(s);
        check(s.status().dirty_files==all&&s.status().last_error==ESP_ERR_TIMEOUT&&s.deadline_us()==f.now+interval&&!f.writes&&!f.held,"batch mount failure retains dirty bits and schedules retry");
        f.request=ESP_OK;f.serial=124;tick(s);
        check(s.status().dirty_files==all&&s.status().last_error==ESP_ERR_INVALID_STATE&&!f.writes&&!f.held,"changed SD serial rejects every write");
        f.serial=123;f.fail_write=contacts_dirty;tick(s);
        check(f.writes==all&&s.status().dirty_files==contacts_dirty&&s.status().last_error==ESP_FAIL&&!s.status().batches_succeeded&&!f.held,"partial write failure retains only failed record class");
        f.fail_write=0;f.writes=0;f.release=ESP_ERR_TIMEOUT;f.keep_request=true;tick(s);
        check(f.writes==contacts_dirty&&!s.status().dirty_files&&s.status().release_pending&&s.status().cleanup_error==ESP_ERR_TIMEOUT&&f.held&&!s.status().batches_succeeded,"retry writes failed class once and reports release failure separately");
        f.release=ESP_OK;f.writes=0;tick(s);
        check(!f.writes&&!f.held&&!s.status().release_pending&&s.deadline_us()<0&&s.status().cleanup_error==ESP_OK,"release-only retry does not rewrite records");
    }
    {
        reset();Store s;FakeDataset d;s.bind(d);f.missing=settings_dirty;assert(s.load(f.now)==ESP_OK);
        bool frozen=false,stopped=false;unsigned restores=0,flushes=0;
        auto prepare=[&](bool safe,bool irq,esp_err_t stop_error){return lifecycle::prepare(safe,[&](){if(frozen)return false;frozen=true;return true;},[&](){++flushes;return s.flush(f.now);},[&](){return irq;},[&](){stopped=true;return stop_error;},[&](){++restores;frozen=false;});};
        check(prepare(false,false,ESP_OK)==ESP_ERR_INVALID_STATE&&!flushes&&!frozen&&!stopped,"busy lifecycle does not flush dirty Store");
        f.fail_write=settings_dirty;
        check(prepare(true,false,ESP_OK)==ESP_FAIL&&!frozen&&!stopped&&restores==1&&s.status().dirty_files==settings_dirty,"real Store flush failure aborts lifecycle before radio stop");
        f.fail_write=0;
        check(prepare(true,true,ESP_OK)==ESP_ERR_INVALID_STATE&&!frozen&&!stopped&&restores==2&&!s.status().dirty_files,"IRQ after successful flush restores admission before radio stop");
        check(prepare(true,false,ESP_FAIL)==ESP_FAIL&&!frozen&&stopped&&restores==3,"radio stop failure restores admission and propagates error");
        stopped=false;
        check(prepare(true,false,ESP_OK)==ESP_OK&&frozen&&stopped&&prepare(true,false,ESP_OK)==ESP_ERR_INVALID_STATE,"successful lifecycle freezes admission and blocks duplicate preparation");
    }
    {
        // Exercise the real recovery template; adapters are only a marker and
        // counters, not actual filesystem, NimBLE, identity or NVS operations.
        for(unsigned fail=0;fail<6;++fail){
            unsigned calls=0;bool pending=true;
            auto step=[&](){return calls++==fail?ESP_FAIL:ESP_OK;};
            auto result=recover_reset({123},[&](uint32_t serial){assert(serial==123);return step();},step,[&](uint32_t serial){assert(serial==123);return step();},step,step,[&](){auto e=step();if(e==ESP_OK)pending=false;return e;});
            check(result==ESP_FAIL&&pending&&calls==fail+1,"reset failure preserves marker and stops at failed step");
            calls=0;
            auto ok=[&](){++calls;return ESP_OK;};
            result=recover_reset({123},[&](uint32_t){return ok();},ok,[&](uint32_t){return ok();},ok,ok,[&](){pending=false;return ok();});
            check(result==ESP_OK&&!pending&&calls==6,"restartable recovery clears marker only after all steps succeed");
        }
    }
    std::printf("STORE_FAULT_HOST_TEST: FINISHED passed=%u failed=0\n",passed);
    return passed==30?0:1;
}
