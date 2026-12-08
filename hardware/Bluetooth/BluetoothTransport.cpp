#include "Internal.h"
#include "BluetoothBonds.h"
#include "EventBus.h"
#include "host/ble_att.h"
#include "host/ble_hs_mbuf.h"
#include "nimble/nimble_port.h"
#include "os/os_mbuf.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <cstring>
namespace hardware::bluetooth {
namespace detail {
    Slot slots[max_consumers]{};
    static ble_gatt_svc_def services[max_consumers+1]{};
    static ble_npl_event tx_event;
    static esp_timer_handle_t retry_timer=nullptr;
    static bool tx_initialized=false;
    static bool tx_event_initialized=false; // lifecycle owner / stopped host only
    static size_t cursor=0;
    static constexpr unsigned max_retries=8;
    bool valid_name(const char *n){return n && n[0] && strnlen(n,max_name_length+1)<=max_name_length;}
    Slot *find(const char *n){if(!valid_name(n))return nullptr;for(auto &s:slots)if(!strcmp(s.name,n))return &s;return nullptr;}
    void notify(Slot &s){if(s.active && s.wake)s.wake();}
    void notify_all(){
        for(auto &s:slots)notify(s);
        // Existing callers hold the data mutex. Publish only bounded value
        // hints; EventBus never dispatches callbacks here or waits for UI.
        // Derive the usable link from accepting + handle (state can be updated
        // immediately after reset_link()). No credential value is copied.
        static events::BluetoothLinkChanged previous{};
        const bool connected = accepting && connection != no_connection;
        const events::BluetoothLinkChanged next{status.connection_generation,
            connected, connected && status.authenticated,
            connected && status.active_pairing_pin != 0};
        if(next.connection_generation == previous.connection_generation &&
           next.connected == previous.connected && next.authenticated == previous.authenticated &&
           next.pairing_available == previous.pairing_available) return;
        previous = next;
        // Loss is counted in EventBus::stats(); current get_status() is authoritative.
        events::publish(next);
    }
    void clear_frames(Slot &s){++s.session_generation;s.failed+=static_cast<uint32_t>(s.tx.count);s.rx.clear();s.tx.clear();s.retries=0;}
    static bool ready(const Slot &s){return accepting && host_ready && s.active && s.subscribed && status.authenticated && connection!=no_connection;}
    static int access(uint16_t conn,uint16_t attr,ble_gatt_access_ctxt *ctx,void *arg){
        Guard g; if(!g.held)return BLE_ATT_ERR_UNLIKELY;
        auto &s=*static_cast<Slot*>(arg);
        if(!accepting || !s.active || conn!=connection || !status.authenticated)return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
        if(ctx->op==BLE_GATT_ACCESS_OP_READ_CHR)return attr==s.tx_handle?0:BLE_ATT_ERR_UNLIKELY;
        if(ctx->op!=BLE_GATT_ACCESS_OP_WRITE_CHR)return BLE_ATT_ERR_UNLIKELY;
        const size_t n=OS_MBUF_PKTLEN(ctx->om);
        if(!n || n>max_frame_size || n+3>status.mtu)return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        WipedFrame f{};f.length=static_cast<uint16_t>(n);
        if(ble_hs_mbuf_to_flat(ctx->om,f.data,f.length,nullptr)!=0)return BLE_ATT_ERR_UNLIKELY;
        if(!s.rx.push(f))return BLE_ATT_ERR_INSUFFICIENT_RES;
        notify(s);return 0;
    }
    static void uuid(ble_uuid128_t &u,const uint8_t *b){u.u.type=BLE_UUID_TYPE_128;memcpy(u.value,b,16);}
    esp_err_t register_gatt(){
        memset(services,0,sizeof services);size_t i=0;
        for(auto &s:slots){if(!s.name[0])continue;
            uuid(s.service_uuid,s.uuids.service);uuid(s.rx_uuid,s.uuids.rx);uuid(s.tx_uuid,s.uuids.tx);
            memset(s.chars,0,sizeof s.chars);s.tx_handle=0;
            s.chars[0].uuid=&s.rx_uuid.u;s.chars[0].access_cb=access;s.chars[0].arg=&s;
            s.chars[0].flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_AUTHEN;
            s.chars[1].uuid=&s.tx_uuid.u;s.chars[1].access_cb=access;s.chars[1].arg=&s;
            s.chars[1].flags=BLE_GATT_CHR_F_READ|BLE_GATT_CHR_F_NOTIFY|BLE_GATT_CHR_F_READ_AUTHEN;s.chars[1].val_handle=&s.tx_handle;
            services[i].type=BLE_GATT_SVC_TYPE_PRIMARY;services[i].uuid=&s.service_uuid.u;services[i++].characteristics=s.chars;
        }
        int rc=ble_gatts_count_cfg(services);if(!rc)rc=ble_gatts_add_svcs(services);
        return rc?ESP_FAIL:ESP_OK;
    }
    static void tx_work(ble_npl_event *){
        // Runs exclusively on NimBLE host. Take one frame per event for fairness.
        TxGuard tx_guard; if(!tx_guard.held)return;
        WipedFrame f{};Slot *selected=nullptr;uint16_t conn=no_connection,handle=0;uint32_t generation=0;
        {
            Guard g;if(!g.held || !accepting)return;
            for(size_t n=0;n<max_consumers;++n){auto &s=slots[(cursor+n)%max_consumers];if(ready(s)&&s.tx.count){selected=&s;cursor=(&s-slots+1)%max_consumers;break;}}
            if(!selected)return;
            f=selected->tx.front();conn=connection;handle=selected->tx_handle;generation=status.connection_generation;
            if(f.length+3>status.mtu){selected->tx.pop();++selected->failed;selected->retries=0;notify(*selected);kick_tx();return;}
        }
        // Host events serialize disconnect and notification submission. Consumer
        // release/re-request is serialized against this function by the TX
        // guard (see core); no stale queue head can be removed after reuse.
        auto *mbuf=ble_hs_mbuf_from_flat(f.data,f.length);
        const int rc=mbuf?ble_gatts_notify_custom(conn,handle,mbuf):BLE_HS_ENOMEM;
        Guard g;if(!g.held || !accepting || connection!=conn || generation!=status.connection_generation || !selected->active || !selected->tx.count)return;
        if(!rc){selected->tx.pop();++selected->submitted;selected->retries=0;notify(*selected);kick_tx();return;}
        const bool transient=rc==BLE_HS_ENOMEM || rc==BLE_HS_EBUSY || rc==BLE_HS_EAGAIN;
        if(transient && ++selected->retries<=max_retries){
            const auto timer_err=esp_timer_start_once(retry_timer,30000);
            if(timer_err==ESP_OK || timer_err==ESP_ERR_INVALID_STATE)return;
        }
        selected->tx.pop();++selected->failed;selected->retries=0;notify(*selected);ESP_LOGW("Bluetooth","TX failed rc=%d",rc);kick_tx();
    }
    static void retry(void *){Guard g;if(g.held)kick_tx();}
    esp_err_t init_tx(){
        if(tx_event_initialized)return ESP_ERR_INVALID_STATE;
        ble_npl_event_init(&tx_event,tx_work,nullptr);
        tx_event_initialized=true;
        esp_timer_create_args_t args{};
        args.callback=retry;args.name="ble-tx-retry";
        const auto err=esp_timer_create(&args,&retry_timer);
        if(err!=ESP_OK)return err;
        {Guard g;tx_initialized=true;cursor=0;}
        return ESP_OK;
    }
    void kick_tx(){if(tx_initialized && accepting && host_ready && !ble_npl_event_is_queued(&tx_event))ble_npl_eventq_put(nimble_port_get_dflt_eventq(),&tx_event);}
    esp_err_t stop_tx(){
        {Guard g;tx_initialized=false;}
        // Callback checks tx_initialized and accepting under the data mutex.
        // No new events may be posted after disabling TX.
        if(retry_timer){
            // The blocking variant also waits for an in-flight callback.
            // Do not hold Guard while waiting: retry() may need that mutex.
            const auto stopped=esp_timer_stop_blocking(retry_timer,pdMS_TO_TICKS(5000));
            if(stopped!=ESP_OK && stopped!=ESP_ERR_INVALID_STATE)return stopped;
            const auto err=esp_timer_delete(retry_timer);
            if(err!=ESP_OK)return err;
            retry_timer=nullptr;
        }
        if(tx_event_initialized && ble_npl_event_is_queued(&tx_event))
            ble_npl_eventq_remove(nimble_port_get_dflt_eventq(),&tx_event);
        return ESP_OK;
    }
    // Only after the host is parked/deleted, or before it was ever launched.
    // Queue removal alone does not return the NPL event allocation.
    esp_err_t deinit_tx_event(){
        if(!tx_event_initialized)return ESP_OK;
        if(retry_timer || tx_initialized || ble_npl_event_is_queued(&tx_event))return ESP_ERR_INVALID_STATE;
        ble_npl_event_deinit(&tx_event);
        tx_event={};
        tx_event_initialized=false;

        return ESP_OK;
    }
}
using namespace detail;
esp_err_t register_transport(const TransportConfig &c){
    LifecycleGuard l;if(!l.held)return ESP_ERR_TIMEOUT;
    Slot *free=nullptr;
    {
        Guard g;if(!g.held)return ESP_ERR_TIMEOUT;
        if(status.state!=State::off)return ESP_ERR_INVALID_STATE;
        if(!valid_name(c.consumer))return ESP_ERR_INVALID_ARG;
        if(find(c.consumer))return ESP_ERR_INVALID_STATE;
        const uint8_t *ids[]={c.uuids.service,c.uuids.rx,c.uuids.tx};
        const uint8_t zero[16]{};
        for(size_t i=0;i<3;i++){if(!memcmp(ids[i],zero,16))return ESP_ERR_INVALID_ARG;for(size_t j=0;j<i;j++)if(!memcmp(ids[i],ids[j],16))return ESP_ERR_INVALID_ARG;}
        for(auto &s:slots){if(!s.name[0]){if(!free)free=&s;continue;}const uint8_t *existing[]={s.uuids.service,s.uuids.rx,s.uuids.tx};for(auto a:ids)for(auto b:existing)if(!memcmp(a,b,16))return ESP_ERR_INVALID_ARG;}
        if(!free)return ESP_ERR_NO_MEM;
    }
    // Lifecycle guard keeps the slot stable across this NVS operation. Never
    // hold the data guard during flash I/O. Failed scope write fails closed.
    auto e=note_bond_scope(c.consumer);if(e!=ESP_OK)return e;
    Guard g;if(!g.held)return ESP_ERR_TIMEOUT;
    strcpy(free->name,c.consumer);free->uuids=c.uuids;free->wake=c.wake;return ESP_OK;
}
esp_err_t unregister_transport(const char *n) {
    LifecycleGuard l;
    Guard g;
    if(!l.held||!g.held)return ESP_ERR_TIMEOUT;
    if(status.state!=State::off)return ESP_ERR_INVALID_STATE;
    auto *s=find(n);
    if(!s)return ESP_ERR_NOT_FOUND;
    s->name[0]=0;
    s->wake=nullptr;
    clear_frames(*s);
    s->failed=s->submitted=0;
    return ESP_OK;
}
static TransportStatus transport_status_locked(const char *n){
    TransportStatus out{};auto *s=find(n);if(!s)return out;
    out.registered=true;out.active=s->active;out.ready=ready(*s);
    out.session_generation=s->session_generation;out.mtu=status.mtu;
    out.rx_pending=s->rx.count;out.tx_pending=s->tx.count;
    out.tx_failed=s->failed;out.tx_submitted=s->submitted;return out;
}
TransportStatus get_transport_status(const char *n){Guard g;return g.held?transport_status_locked(n):TransportStatus{};}
LinkSnapshot get_link_snapshot(const char *n){
    Guard g;LinkSnapshot out{};if(!g.held)return out;
    out.state=status.state;out.connection_generation=status.connection_generation;
    out.encrypted=status.encrypted;out.authenticated=status.authenticated;
    out.transport=transport_status_locked(n);return out;
}
bool receive(const char *n,Frame &f) {
    Guard g;
    if(!g.held)return false;
    auto *s=find(n);
    if(!s||!s->active||!s->rx.count)return false;
    f=s->rx.front();
    s->rx.pop();
    return true;
}
bool receive_for_session(const char *n,uint32_t generation,Frame &f) {
    Guard g;
    if(!g.held)return false;
    auto *s=find(n);
    if(!s||!ready(*s)||s->session_generation!=generation||!s->rx.count)return false;
    f=s->rx.front();
    s->rx.pop();
    return true;
}
namespace {
    esp_err_t send_frame(const char *n,const uint8_t *data,size_t len,bool check_session,uint32_t generation){
        if(!data||!len||len>max_frame_size) return ESP_ERR_INVALID_ARG;
        Guard g;
        if(!g.held) return ESP_ERR_TIMEOUT;
        auto *s=find(n);
        if(!s) return ESP_ERR_NOT_FOUND;
        if(!ready(*s)||(check_session&&s->session_generation!=generation)) return ESP_ERR_INVALID_STATE;
        if(len+3>status.mtu) return ESP_ERR_INVALID_SIZE;
        WipedFrame f{};
        f.length=static_cast<uint16_t>(len);
        memcpy(f.data,data,len);
        if(!s->tx.push(f)) return ESP_ERR_NO_MEM;
        kick_tx();
        return ESP_OK;
    }
}
esp_err_t send_for_session(const char *n,uint32_t generation,const uint8_t *data,size_t len){return send_frame(n,data,len,true,generation);}
bool can_send(const char *n,size_t len) {
    Guard g;
    if(!g.held)return false;
    auto *s=find(n);
    return s&&ready(*s)&&len&&len<=max_frame_size&&len+3<=status.mtu&&s->tx.count<queue_capacity;
}
esp_err_t send(const char *n,const uint8_t *data,size_t len){return send_frame(n,data,len,false,0);}
}
