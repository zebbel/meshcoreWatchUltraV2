#include "Bluetooth.h"
#include "BluetoothTransport.h"
#include "Scheduler.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_pm.h"
#include <cstdio>
#include <cstring>
namespace hardware::verification {
namespace {
    using namespace hardware::bluetooth;
    constexpr const char *tag="BLE_TEST";
    constexpr const char *a="VerificationA",*b="VerificationB";
    constexpr Uuids ua={
        {0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x01,0x00,0x40,0x6e},
        {0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x02,0x00,0x40,0x6e},
        {0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x03,0x00,0x40,0x6e}};
    constexpr Uuids ub={
        {0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x01,0x00,0x41,0x6e},
        {0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x02,0x00,0x41,0x6e},
        {0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x03,0x00,0x41,0x6e}};
    void wake(){scheduler::wake();}
    bool check(bool ok,const char *label){if(ok)ESP_LOGI(tag,"PASS: %s",label);else ESP_LOGE(tag,"FAIL: %s",label);return ok;}
    bool result(esp_err_t e,const char *label){if(e!=ESP_OK)ESP_LOGE(tag,"%s: %s",label,esp_err_to_name(e));return check(e==ESP_OK,label);}
    void heap(const char *label){ESP_LOGI(tag,"%s internal heap=%u largest=%u",label,(unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));}
    int64_t restart_deadline=0;
    unsigned restart_count=0;
    bool command(const char *n,const Frame &f,const char *s){return !strcmp(n,a)&&f.length==strlen(s)&&!memcmp(f.data,s,f.length);}
    // Diagnostic snapshot only: acquired locks can change immediately afterwards.
    // Do not change PM policy, acquire a lock, or schedule periodic work here.
    void pm_status(const char *n){
        esp_pm_config_t cfg{};
        esp_pm_lock_stats_t stats[ESP_PM_LOCK_MAX]{};
        if(esp_pm_get_configuration(&cfg)!=ESP_OK || esp_pm_get_lock_stats_all(stats)!=ESP_OK){
            static constexpr char msg[]="PM query failed";
            result(send(n,reinterpret_cast<const uint8_t *>(msg),sizeof(msg)-1),"PM status queued");
            return;
        }
        const auto count=stats[ESP_PM_NO_LIGHT_SLEEP].acquired;
        char msg[40]{};
        const int len=std::snprintf(msg,sizeof msg,"LS=%u lock=%u",(unsigned)cfg.light_sleep_enable,(unsigned)count);
        if(len>0 && static_cast<size_t>(len)<sizeof msg && static_cast<size_t>(len)<=get_status().mtu-3u){
            result(send(n,reinterpret_cast<const uint8_t *>(msg),static_cast<size_t>(len)),"PM status queued");
        }
        ESP_LOGI(tag,"PM: min=%d max=%d auto_ls=%u no_ls_acquired=%u",cfg.min_freq_mhz,cfg.max_freq_mhz,(unsigned)cfg.light_sleep_enable,(unsigned)count);
        esp_pm_dump_locks(stdout);
    }
    void drain(const char *n){
        // Bounded work per Main pass. Do not remove a pending RX frame if TX is
        // congested; commands and echo are intentionally verification-only.
        for(size_t i=0;i<queue_capacity;i++){
            auto t=get_transport_status(n);if(!t.ready||t.tx_pending>=queue_capacity)return;
            Frame f{};if(!receive(n,f))return;
            if(command(n,f,"PM_STATUS")){pm_status(n);continue;}
            if(command(n,f,"RELEASE_B")){auto before=get_status();if(result(release(b),"Release B"))check(get_status().connection_generation==before.connection_generation&&get_transport_status(a).active&&!get_transport_status(b).active,"A survives B release");continue;}
            if(command(n,f,"REQUEST_B")){result(request(b),"Request B again");continue;}
            if(command(n,f,"RESTART")){
                ESP_LOGI(tag,"Restart cycle %u requested at uptime %lld us",restart_count+1,(long long)scheduler::now_us());
                if(get_transport_status(b).active && !result(release(b),"Release B before stop"))return;
                if(result(release(a),"Last release")){check(get_status().state==State::off,"Stack off");heap("After stop");restart_deadline=scheduler::now_us()+5000000;}
                return;
            }
            auto e=send(n,f.data,f.length);if(e==ESP_OK)ESP_LOGI(tag,"%s echo queued: %u bytes",n,(unsigned)f.length);else ESP_LOGE(tag,"%s echo rejected: %s",n,esp_err_to_name(e));
        }
        if(get_transport_status(n).rx_pending)scheduler::wake();
    }
}
void loop(){
    static bool attempted=false,ok=false;
    static Status previous{};static bool first_report=true;
    static TransportStatus last_a{},last_b{};
    if(!attempted){attempted=true;heap("Before init");
        if(!result(configure({"MeshCore V2 BLE Test",0}),"Configure"))return;
        if(!result(register_transport({a,ua,wake}),"Register A"))return;
        if(!result(register_transport({b,ub,wake}),"Register B"))return;
        check(register_transport({a,ua,wake})==ESP_ERR_INVALID_STATE,"Duplicate registration rejected");
        check(release(a)==ESP_ERR_INVALID_STATE,"Unmatched release rejected");
        if(!result(request(a),"First request"))return;
        check(request(a)==ESP_ERR_INVALID_STATE,"Duplicate request rejected");
        if(!result(request(b),"Second request")){release(a);return;}
        check(get_status().active_consumers==2,"Two consumers active");
        check(unregister_transport(b)==ESP_ERR_INVALID_STATE,"Live database change rejected");
        uint8_t oversized[max_frame_size+1]{};check(send(a,oversized,sizeof oversized)==ESP_ERR_INVALID_ARG,"Oversized frame rejected");
        heap("After init");ok=true;
    }
    if(!ok)return;
    if(restart_deadline){if(scheduler::now_us()<restart_deadline){scheduler::request_deadline(restart_deadline);return;}restart_deadline=0;if(!result(request(a),"Restart A"))return;if(!result(request(b),"Restart B")){release(a);ok=false;return;}
        ++restart_count;
        ESP_LOGI(tag,"Restart cycle %u requests accepted at uptime %lld us; awaiting host sync",restart_count,(long long)scheduler::now_us());
        heap("After restart");}
    auto s=get_status();auto ta=get_transport_status(a),tb=get_transport_status(b);
    if(first_report||s.state!=previous.state||s.mtu!=previous.mtu||s.active_pairing_pin!=previous.active_pairing_pin||s.connection_generation!=previous.connection_generation||s.active_consumers!=previous.active_consumers||ta.ready!=last_a.ready||tb.ready!=last_b.ready||ta.tx_failed!=last_a.tx_failed||tb.tx_failed!=last_b.tx_failed||ta.tx_submitted!=last_a.tx_submitted||tb.tx_submitted!=last_b.tx_submitted){
        ESP_LOGI(tag,"state=%u mtu=%u authenticated=%u consumers=%u generation=%lu ready A/B=%u/%u submitted=%lu/%lu failed=%lu/%lu",(unsigned)s.state,(unsigned)s.mtu,(unsigned)s.authenticated,(unsigned)s.active_consumers,(unsigned long)s.connection_generation,(unsigned)ta.ready,(unsigned)tb.ready,(unsigned long)ta.tx_submitted,(unsigned long)tb.tx_submitted,(unsigned long)ta.tx_failed,(unsigned long)tb.tx_failed);
        if(s.active_pairing_pin && s.active_pairing_pin!=previous.active_pairing_pin)ESP_LOGI(tag,"TEMPORARY verification pairing PIN: %06lu",(unsigned long)s.active_pairing_pin);
        first_report=false;previous=s;last_a=ta;last_b=tb;
    }
    drain(a);if(!restart_deadline)drain(b);if(restart_deadline)scheduler::request_deadline(restart_deadline);
}
}
