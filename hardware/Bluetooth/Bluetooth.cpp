#include "Internal.h"
#include "ConnectionTiming.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_bt.h"
#include <cstring>
extern "C" void ble_store_config_init(void);
namespace hardware::bluetooth {
namespace detail {
    Status status{};
    uint16_t connection=no_connection;
    bool host_ready=false,accepting=false;
    static StaticSemaphore_t data_storage{},life_storage{},tx_storage{},exit_storage{};
    static SemaphoreHandle_t data_mutex=nullptr,life_mutex=nullptr,tx_mutex=nullptr,host_exit=nullptr;
    static portMUX_TYPE creation=portMUX_INITIALIZER_UNLOCKED;
    static SemaphoreHandle_t mutex(SemaphoreHandle_t &h,StaticSemaphore_t &s){portENTER_CRITICAL(&creation);if(!h)h=xSemaphoreCreateMutexStatic(&s);auto out=h;portEXIT_CRITICAL(&creation);return out;}
    Guard::Guard():m(mutex(data_mutex,data_storage)),held(m&&xSemaphoreTake(m,portMAX_DELAY)==pdTRUE){} Guard::~Guard(){if(held)xSemaphoreGive(m);}
    LifecycleGuard::LifecycleGuard():m(mutex(life_mutex,life_storage)),held(m&&xSemaphoreTake(m,portMAX_DELAY)==pdTRUE){} LifecycleGuard::~LifecycleGuard(){if(held)xSemaphoreGive(m);}
    TxGuard::TxGuard():m(mutex(tx_mutex,tx_storage)),held(m&&xSemaphoreTake(m,portMAX_DELAY)==pdTRUE){} TxGuard::~TxGuard(){if(held)xSemaphoreGive(m);}
    static char name[32]{};
    static uint32_t pin=0;
    static uint8_t own_addr=0;
    static bool stack_started=false;
    static TaskHandle_t host_handle=nullptr;
    static ble_npl_event shutdown_event;
    static bool shutdown_event_initialized=false;
    static StaticSemaphore_t quiesce_storage{};
    static SemaphoreHandle_t quiesced=nullptr;
    static int quiesce_result=0;
    static esp_err_t tx_cleanup_result=ESP_OK;
    static bool startup_cleanup_failed=false;
    static bool advertising_active=false; // host context only
    static bool shutting_down=false; // host context only
    static constexpr const char *tag="Bluetooth";
    static int gap(ble_gap_event *e,void *);
    // Timing data shares the existing data mutex; GAP APIs remain host-owned
    // and are never invoked under that mutex.
    static ConnectionTiming timing;
    static ConnectionParameters parameters(const ble_gap_conn_desc &d){
        return {d.conn_itvl,d.conn_latency,d.supervision_timeout};
    }
    static bool transport_ready(){ // data mutex held
        if(!accepting || !status.authenticated || !status.encrypted)return false;
        for(const auto &s:slots)if(s.active && s.subscribed)return true;
        return false;
    }
    static void maybe_request_interval(uint16_t handle){
        if(!request_longer_interval || shutting_down)return;
        uint16_t supervision=0;
        uint32_t generation=0;
        {
            Guard g;
            if(!g.held || connection!=handle || !timing.consider(request_longer_interval,transport_ready()))return;
            supervision=timing.value.supervision;
            generation=status.connection_generation;
        }
        // A request, not a local override. The phone can reject it, choose a
        // different interval, or later change it. No application retry or
        // forced disconnect on refusal. The SDK can terminate on procedure
        // timeout; preserve existing reconnect behavior, latency and timeout.
        ble_gap_upd_params p{};
        p.itvl_min=target_min;p.itvl_max=target_max;p.latency=0;
        p.supervision_timeout=supervision;
        const int rc=ble_gap_update_params(handle,&p);
        Guard g;
        if(g.held && connection==handle && status.connection_generation==generation)timing.submitted(rc);
    }
    void reset_link(){timing.reset_link();connection=no_connection;++status.connection_generation;status.mtu=23;status.active_pairing_pin=0;status.encrypted=status.authenticated=false;for(auto &s:slots){s.subscribed=false;clear_frames(s);}notify_all();}
    static void advertise(bool fast){
        {Guard g;if(!g.held||!accepting||!host_ready||connection!=no_connection)return;}
        if(shutting_down || advertising_active || ble_gap_adv_active())return;
        // Advertise first registered UUID (MeshCore should register first); all
        // registered services remain discoverable over GATT. Legacy adv is 31 bytes.
        ble_hs_adv_fields adv{};adv.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
        for(auto &s:slots)if(s.name[0]){adv.uuids128=&s.service_uuid;adv.num_uuids128=1;adv.uuids128_is_complete=0;break;}
        int rc=ble_gap_adv_set_fields(&adv);
        ble_hs_adv_fields scan{};scan.name=reinterpret_cast<uint8_t*>(name);scan.name_len=strlen(name);scan.name_is_complete=1;
        if(!rc)rc=ble_gap_adv_rsp_set_fields(&scan);
        ble_gap_adv_params p{};p.conn_mode=BLE_GAP_CONN_MODE_UND;p.disc_mode=BLE_GAP_DISC_MODE_GEN;p.itvl_min=fast?160:400;p.itvl_max=fast?240:560;
        if(!rc)rc=ble_gap_adv_start(own_addr,nullptr,fast?30000:BLE_HS_FOREVER,&p,gap,nullptr);
        advertising_active=(rc==0);
        Guard g;if(!g.held||!accepting)return;status.state=rc?State::idle:State::advertising;timing.advertising(rc?0:p.itvl_min,rc?0:p.itvl_max);notify_all();if(rc)ESP_LOGE(tag,"Advertising failed rc=%d",rc);
    }
    static void sync(){{Guard g;if(!g.held||!accepting)return;}int rc=ble_hs_util_ensure_addr(0);if(!rc)rc=ble_hs_id_infer_auto(0,&own_addr);{Guard g;if(!g.held||!accepting)return;host_ready=!rc;status.state=State::idle;notify_all();}if(!rc)advertise(true);else ESP_LOGE(tag,"Address setup failed rc=%d",rc);}
    static void reset(int reason){advertising_active=false;Guard g;if(!g.held)return;host_ready=false;reset_link();if(accepting)status.state=State::starting;ESP_LOGW(tag,"Host reset %d",reason);}
    static int gap(ble_gap_event *e,void *){
        switch(e->type){
        case BLE_GAP_EVENT_CONNECT:
            advertising_active=false;
            if(shutting_down){
                if(e->connect.status==0){
                    {Guard g;if(g.held)connection=e->connect.conn_handle;}
                    ble_gap_terminate(e->connect.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
                }
                break;
            }
            if(e->connect.status){advertise(true);break;}
            {bool allow=false;
             ble_gap_conn_desc desc{};const bool known=ble_gap_conn_find(e->connect.conn_handle,&desc)==0;
             {Guard g;if(!g.held)break;reset_link();connection=e->connect.conn_handle;allow=accepting;if(allow)status.state=State::connected;timing.parameters(known,parameters(desc));notify_all();}
             if(allow){int rc=ble_gap_security_initiate(e->connect.conn_handle);if(rc)ESP_LOGW(tag,"Security initiate rc=%d",rc);}
             // If release has begun, the pending host shutdown event will
             // terminate this link. Do not start a new security procedure.
            }
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            {Guard g;if(!g.held)return 0;timing.disconnected(e->disconnect.reason);reset_link();if(accepting)status.state=State::idle;}
            advertise(true);break;
        case BLE_GAP_EVENT_ADV_COMPLETE: advertising_active=false;advertise(false);break;
        case BLE_GAP_EVENT_MTU:{Guard g;if(g.held&&connection==e->mtu.conn_handle){status.mtu=e->mtu.value;notify_all();kick_tx();}}break;
        case BLE_GAP_EVENT_SUBSCRIBE:
            {Guard g;if(g.held&&connection==e->subscribe.conn_handle){for(auto &s:slots)if(s.tx_handle==e->subscribe.attr_handle){const bool subscribed=e->subscribe.cur_notify!=0;if(s.subscribed!=subscribed){clear_frames(s);s.subscribed=subscribed;timing.changed();}notify(s);}kick_tx();}}
            maybe_request_interval(e->subscribe.conn_handle);
            break;
        case BLE_GAP_EVENT_CONN_UPDATE:{
            ble_gap_conn_desc desc{};
            const bool known=ble_gap_conn_find(e->conn_update.conn_handle,&desc)==0;
            Guard g;
            if(g.held&&connection==e->conn_update.conn_handle)timing.updated(e->conn_update.status,known,parameters(desc));
            break;
        }
        case BLE_GAP_EVENT_PASSKEY_ACTION:
            if(e->passkey.params.action==BLE_SM_IOACT_DISP){ble_sm_io io{};io.action=BLE_SM_IOACT_DISP;io.passkey=pin?pin:100000+esp_random()%900000;int rc=ble_sm_inject_io(e->passkey.conn_handle,&io);Guard g;if(g.held&&accepting&&connection==e->passkey.conn_handle){status.active_pairing_pin=rc?0:io.passkey;notify_all();}}break;
        case BLE_GAP_EVENT_ENC_CHANGE:{
            ble_gap_conn_desc d{};const bool known=ble_gap_conn_find(e->enc_change.conn_handle,&d)==0;bool enc=e->enc_change.status==0&&known&&d.sec_state.encrypted;bool auth=enc&&d.sec_state.authenticated&&d.sec_state.bonded;
            {Guard g;if(!g.held||connection!=e->enc_change.conn_handle)return 0;status.active_pairing_pin=0;if(status.authenticated&&!auth){for(auto &s:slots)clear_frames(s);}if(status.encrypted!=enc || status.authenticated!=auth)timing.changed();timing.parameters(known,parameters(d));status.encrypted=enc;status.authenticated=auth;if(accepting)status.state=auth?State::authenticated:State::connected;notify_all();kick_tx();}
            if(!auth && !shutting_down){
                ble_gap_terminate(e->enc_change.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
            }
            if(auth)maybe_request_interval(e->enc_change.conn_handle);
            break;
        }
        case BLE_GAP_EVENT_REPEAT_PAIRING:{ble_gap_conn_desc d{};if(ble_gap_conn_find(e->repeat_pairing.conn_handle,&d)==0&&ble_store_util_delete_peer(&d.peer_id_addr)==0)return BLE_GAP_REPEAT_PAIRING_RETRY;return BLE_GAP_REPEAT_PAIRING_IGNORE;}
        case BLE_GAP_EVENT_NOTIFY_TX:{Guard g;if(g.held&&accepting)kick_tx();}break;
        default:break;
        }return 0;
    }
    // Run shutdown preparation on the host queue, after any in-flight TX.
    static void prepare_shutdown(ble_npl_event *){
        shutting_down=true;
        tx_cleanup_result=stop_tx();
        if(tx_cleanup_result!=ESP_OK){xSemaphoreGive(quiesced);return;}
        int rc=0;
        if(ble_gap_adv_active()){
            rc=ble_gap_adv_stop();
            if(rc==BLE_HS_EALREADY)rc=0;
        }
        advertising_active=false;
        uint16_t conn=no_connection;
        {Guard g;if(g.held)conn=connection;}
        if(!rc && conn!=no_connection){
            rc=ble_gap_terminate(conn,BLE_ERR_REM_USER_CONN_TERM);
            if(rc==BLE_HS_ENOTCONN || rc==BLE_HS_EALREADY)rc=0;
        }
        quiesce_result=rc;
        xSemaphoreGive(quiesced);
    }
    static void host(void *){
        nimble_port_run();
        // No more SDK calls from this task. The lifecycle owner deletes the
        // parked task synchronously before deinitializing host/controller.
        xSemaphoreGive(host_exit);
        for(;;)vTaskSuspend(nullptr);
    }
    static esp_err_t start(){
        startup_cleanup_failed=false;
        const auto controller=esp_bt_controller_get_status();

        if(controller!=ESP_BT_CONTROLLER_STATUS_IDLE)return ESP_ERR_INVALID_STATE;
        auto err=nimble_port_init();if(err!=ESP_OK)return err;
        stack_started=true;
        ble_svc_gap_init();ble_svc_gatt_init();
        if(ble_svc_gap_device_name_set(name)!=0)return ESP_FAIL;
        err=register_gatt();if(err!=ESP_OK)return err;
        ble_hs_cfg.sync_cb=sync;ble_hs_cfg.reset_cb=reset;ble_hs_cfg.store_status_cb=ble_store_util_status_rr;
        ble_hs_cfg.sm_io_cap=BLE_HS_IO_DISPLAY_ONLY;ble_hs_cfg.sm_bonding=1;ble_hs_cfg.sm_mitm=1;ble_hs_cfg.sm_sc=1;
        ble_hs_cfg.sm_our_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;ble_hs_cfg.sm_their_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
        ble_store_config_init();if(ble_att_set_preferred_mtu(517)!=0)return ESP_FAIL;
        if(!host_exit)host_exit=xSemaphoreCreateBinaryStatic(&exit_storage);
        if(!quiesced)quiesced=xSemaphoreCreateBinaryStatic(&quiesce_storage);
        if(!host_exit||!quiesced)return ESP_ERR_NO_MEM;
        xSemaphoreTake(host_exit,0);
        xSemaphoreTake(quiesced,0);
        shutting_down=false;advertising_active=false;quiesce_result=0;tx_cleanup_result=ESP_OK;
        if(shutdown_event_initialized)return ESP_ERR_INVALID_STATE;
        ble_npl_event_init(&shutdown_event,prepare_shutdown,nullptr);
        shutdown_event_initialized=true;
        err=init_tx();if(err!=ESP_OK)return err;
        if(xTaskCreate(host,"nimble_host",6144,nullptr,configMAX_PRIORITIES-4,&host_handle)!=pdPASS){
            startup_cleanup_failed=stop_tx()!=ESP_OK;
            return ESP_ERR_NO_MEM;
        }
        return ESP_OK;
    }
    // Called only when no host callback can still be executing. Keep the
    // SDK NPL pools alive until both application events have been released.
    static esp_err_t cleanup_events(){
        auto err=deinit_tx_event();
        if(err!=ESP_OK)return err;
        if(shutdown_event_initialized){
            if(ble_npl_event_is_queued(&shutdown_event))
                ble_npl_eventq_remove(nimble_port_get_dflt_eventq(),&shutdown_event);
            ble_npl_event_deinit(&shutdown_event);
            shutdown_event={};
            shutdown_event_initialized=false;

        }
        return ESP_OK;
    }
    static esp_err_t stop(){
        // Called only by application task, with no data or TX guard held.

        ble_npl_eventq_put(nimble_port_get_dflt_eventq(),&shutdown_event);
        if(xSemaphoreTake(quiesced,pdMS_TO_TICKS(5000))!=pdTRUE)return ESP_ERR_TIMEOUT;
        if(tx_cleanup_result!=ESP_OK)return tx_cleanup_result;
        if(quiesce_result){ESP_LOGE(tag,"GAP shutdown rc=%d",quiesce_result);return ESP_FAIL;}
        // Wait for the GAP disconnect callback before stopping the host.
        const int64_t deadline=esp_timer_get_time()+5000000;
        for(;;){
            bool disconnected=false;
            {Guard g;if(g.held)disconnected=connection==no_connection;}
            if(disconnected)break;
            if(esp_timer_get_time()>=deadline)return ESP_ERR_TIMEOUT;
            vTaskDelay(pdMS_TO_TICKS(10)>0?pdMS_TO_TICKS(10):1);
        }

        int rc=nimble_port_stop();if(rc){ESP_LOGE(tag,"Host stop rc=%d",rc);return ESP_FAIL;}
        if(xSemaphoreTake(host_exit,pdMS_TO_TICKS(5000))!=pdTRUE)return ESP_ERR_TIMEOUT;
        // ESP-IDF SMP: do not delete a task that may still be running on the
        // other CPU. It has returned from nimble_port_run and parks itself.
        const int64_t park_deadline=esp_timer_get_time()+5000000;
        while(eTaskGetState(host_handle)!=eSuspended){
            if(esp_timer_get_time()>=park_deadline)return ESP_ERR_TIMEOUT;
            vTaskDelay(1);
        }
        vTaskDelete(host_handle);host_handle=nullptr;
        auto err=cleanup_events();
        if(err!=ESP_OK)return err;

        err=nimble_port_deinit();
        if(err!=ESP_OK)return err;
        stack_started=false;
        const auto controller=esp_bt_controller_get_status();

        return controller==ESP_BT_CONTROLLER_STATUS_IDLE?ESP_OK:ESP_ERR_INVALID_STATE;
    }
}
using namespace detail;
esp_err_t configure(const Config &c){LifecycleGuard l;Guard g;if(!l.held||!g.held)return ESP_ERR_TIMEOUT;if(status.state!=State::off)return ESP_ERR_INVALID_STATE;if(!c.device_name||!c.device_name[0]||strnlen(c.device_name,30)>29||(c.pairing_pin&&(c.pairing_pin<100000||c.pairing_pin>999999)))return ESP_ERR_INVALID_ARG;strcpy(name,c.device_name);pin=c.pairing_pin;return ESP_OK;}
Status get_status(){Guard g;return g.held?status:Status{};}
TimingDiagnostics get_timing_diagnostics(){
    Guard g;
    if(!g.held)return {};
    auto d=timing.value;
    d.available=true;d.interval_experiment=request_longer_interval;
    d.state=status.state;d.connection_generation=status.connection_generation;
    d.transport_ready=transport_ready();
    return d;
}
esp_err_t request(const char *n){
    LifecycleGuard l;if(!l.held)return ESP_ERR_TIMEOUT;Slot *s=nullptr;bool first=false;
    {Guard g;if(!g.held)return ESP_ERR_TIMEOUT;s=find(n);if(!s)return ESP_ERR_NOT_FOUND;if(s->active){ESP_LOGE(tag,"Duplicate request: %s",n);return ESP_ERR_INVALID_STATE;}if(!name[0]||status.state==State::fault||status.state==State::stopping)return ESP_ERR_INVALID_STATE;
    first=status.active_consumers==0;s->active=true;timing.changed();++status.active_consumers;clear_frames(*s);if(first){accepting=true;status.state=State::starting;}notify_all();}
    if(!first)return ESP_OK;
    auto err=start();if(err==ESP_OK){ESP_LOGI(tag,"First request: %s",n);return ESP_OK;}
    // Host was not launched if start failed. Roll back SDK registration.
    esp_err_t cleanup=ESP_OK;{Guard g;accepting=false;s->active=false;status.active_consumers=0;host_ready=false;reset_link();}
    if(startup_cleanup_failed)cleanup=ESP_FAIL;
    else if(stack_started){
        cleanup=stop_tx();
        if(cleanup==ESP_OK)cleanup=cleanup_events();
        if(cleanup==ESP_OK)cleanup=nimble_port_deinit();
        if(cleanup==ESP_OK)stack_started=false;
    }
    if(esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_IDLE)cleanup=ESP_ERR_INVALID_STATE;
    {Guard g;status.state=cleanup==ESP_OK?State::off:State::fault;notify_all();}
    if(cleanup!=ESP_OK)ESP_LOGE(tag,"Startup rollback uncertain; reboot required");
    return err;
}
esp_err_t release(const char *n){
    LifecycleGuard l;if(!l.held)return ESP_ERR_TIMEOUT;bool last=false;
    {TxGuard t;Guard g;if(!t.held||!g.held)return ESP_ERR_TIMEOUT;auto *s=find(n);if(!s||!s->active){ESP_LOGE(tag,"Unmatched release");return ESP_ERR_INVALID_STATE;}s->active=false;timing.changed();clear_frames(*s);last=--status.active_consumers==0;if(last){accepting=false;status.state=State::stopping;}notify_all();}
    if(!last)return ESP_OK;
    auto err=stop();{Guard g;host_ready=false;reset_link();status.state=err==ESP_OK?State::off:State::fault;notify_all();}
    if(err!=ESP_OK)ESP_LOGE(tag,"Shutdown uncertain; reboot required: %s",esp_err_to_name(err));else ESP_LOGI(tag,"Last release; stopped");return err;
}
}
