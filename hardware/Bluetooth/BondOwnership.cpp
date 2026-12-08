#include "BluetoothBonds.h"
#include "Internal.h"
#include "BondLedger.h"
#include "NVS.h"
#include "host/ble_gap.h"
#include "host/ble_store.h"
#include "nimble/nimble_port.h"
#include "esp_bt.h"
#include <cstring>
extern "C" void ble_store_config_init(void);
namespace hardware::bluetooth {
namespace {
using namespace hardware::nvs;
constexpr char ns[]="bleownership",owner_key[]="scope",ledger_key[]="peers";
esp_err_t load_owner(char (&owner)[max_name_length+1]){
    Handle h;size_t n=sizeof(owner);owner[0]=0;auto e=open(ns,Access::read_only,h);
    if(e==ESP_OK)e=read_string(h,owner_key,owner,&n);
    close(h);
    if(is_not_found(e)){owner[0]=0;return ESP_OK;}
    if(e==ESP_OK&&(!n||n>sizeof(owner)||owner[n-1]!=0))return ESP_ERR_INVALID_RESPONSE;
    return e;
}
esp_err_t save_owner(const char *owner){
    Handle h;auto e=open(ns,Access::read_write,h);if(e==ESP_OK)e=write_string(h,owner_key,owner);if(e==ESP_OK)e=commit(h);close(h);return e;
}
esp_err_t load_ledger(BondLedger &v){
    Handle h;uint8_t raw[bond_ledger_size]{};size_t n=sizeof(raw);v={};auto e=open(ns,Access::read_only,h);
    if(e==ESP_OK)e=read_blob(h,ledger_key,raw,&n);
    close(h);
    if(is_not_found(e))return ESP_OK;
    if(e!=ESP_OK)return e;
    return decode_bond_ledger(raw,n,v)?ESP_OK:ESP_ERR_INVALID_RESPONSE;
}
esp_err_t save_ledger(const BondLedger &v){
    Handle h;uint8_t raw[bond_ledger_size]{};if(!encode_bond_ledger(v,raw,sizeof(raw)))return ESP_ERR_INVALID_ARG;
    auto e=open(ns,Access::read_write,h);if(e==ESP_OK)e=write_blob(h,ledger_key,raw,sizeof(raw));if(e==ESP_OK)e=commit(h);close(h);return e;
}
esp_err_t check_known_peers(const BondLedger &ledger){
    struct Check {const BondLedger &ledger;bool unknown=false;} check{ledger};
    auto visit=[](int,union ble_store_value *value,void *arg)->int{
        auto &c=*static_cast<Check*>(arg);
        BondPeer p{};p.type=value->sec.peer_addr.type;std::memcpy(p.address,value->sec.peer_addr.val,6);
        if(!valid_bond_peer(p)||!c.ledger.contains(p))c.unknown=true;
        return 0;
    };
    if(ble_store_iterate(BLE_STORE_OBJ_TYPE_OUR_SEC,visit,&check)!=0||ble_store_iterate(BLE_STORE_OBJ_TYPE_PEER_SEC,visit,&check)!=0)return ESP_FAIL;
    return check.unknown?ESP_ERR_NOT_SUPPORTED:ESP_OK;
}
}
// Caller already owns LifecycleGuard; host is off during registration.
esp_err_t detail::note_bond_scope(const char *consumer){
    if(!detail::valid_name(consumer)||!std::strcmp(consumer,shared_scope))return ESP_ERR_INVALID_ARG;
    char owner[max_name_length+1]{};auto e=load_owner(owner);if(e!=ESP_OK)return e;
    const char *next=next_scope(owner,consumer);return std::strcmp(next,owner)?save_owner(next):ESP_OK;
}
esp_err_t remember_exclusive_bond(const char *consumer,uint32_t generation){
    using namespace detail;
    LifecycleGuard life;if(!life.held)return ESP_ERR_TIMEOUT;
    uint16_t conn=no_connection;uint32_t link_generation=0;
    {
        Guard g;if(!g.held)return ESP_ERR_TIMEOUT;
        auto *s=find(consumer);
        if(!s||!s->active||!s->subscribed||!status.authenticated||!status.encrypted||connection==no_connection||s->session_generation!=generation)return ESP_ERR_INVALID_STATE;
        for(auto &slot:slots)if(slot.name[0]&& &slot!=s)return ESP_ERR_NOT_SUPPORTED;
        conn=connection;link_generation=status.connection_generation;
    }
    // Never call a host API while holding the Bluetooth data mutex.
    ble_gap_conn_desc d{};if(ble_gap_conn_find(conn,&d)!=0||!d.sec_state.bonded||!d.sec_state.authenticated||!d.sec_state.encrypted)return ESP_ERR_INVALID_STATE;
    {
        Guard g;if(!g.held)return ESP_ERR_TIMEOUT;
        auto *s=find(consumer);
        if(!s||s->session_generation!=generation||connection!=conn||status.connection_generation!=link_generation||!status.authenticated)return ESP_ERR_INVALID_STATE;
    }
    char owner[max_name_length+1]{};auto e=load_owner(owner);if(e!=ESP_OK)return e;
    if(!exclusive_scope(owner,consumer))return ESP_ERR_NOT_SUPPORTED;
    BondPeer peer;peer.type=d.peer_id_addr.type;std::memcpy(peer.address,d.peer_id_addr.val,6);
    // Do not guess or normalize the SDK's identity address type.
    if(!valid_bond_peer(peer))return ESP_ERR_INVALID_RESPONSE;
    BondLedger ledger;e=load_ledger(ledger);if(e!=ESP_OK)return e;
    if(ledger.contains(peer))return ESP_OK;
    if(!ledger.add(peer))return ESP_ERR_NO_MEM;
    return save_ledger(ledger);
}
esp_err_t verify_exclusive_bonds(const char *consumer){
    using namespace detail;
    LifecycleGuard life;if(!life.held)return ESP_ERR_TIMEOUT;
    {
        Guard g;if(!g.held)return ESP_ERR_TIMEOUT;
        auto *s=find(consumer);if(!s||!s->active||!status.authenticated||!host_ready||status.active_consumers!=1)return ESP_ERR_INVALID_STATE;
        for(auto &slot:slots)if(slot.name[0]&& &slot!=s)return ESP_ERR_NOT_SUPPORTED;
    }
    char owner[max_name_length+1]{};auto e=load_owner(owner);if(e!=ESP_OK)return e;
    if(!exclusive_scope(owner,consumer))return ESP_ERR_NOT_SUPPORTED;
    BondLedger ledger;e=load_ledger(ledger);if(e!=ESP_OK)return e;
    // Reject rather than leave an old unclassified credential active after reset.
    return check_known_peers(ledger);
}
esp_err_t forget_exclusive_bonds(const char *consumer){
    using namespace detail;
    LifecycleGuard life;if(!life.held)return ESP_ERR_TIMEOUT;
    {
        Guard g;if(!g.held)return ESP_ERR_TIMEOUT;
        if(status.state!=State::off||status.active_consumers||connection!=no_connection)return ESP_ERR_INVALID_STATE;
        for(auto &s:slots)if(s.name[0])return ESP_ERR_INVALID_STATE;
    }
    char owner[max_name_length+1]{};auto e=load_owner(owner);if(e!=ESP_OK)return e;
    if(!exclusive_scope(owner,consumer))return ESP_ERR_NOT_SUPPORTED;
    BondLedger ledger;e=load_ledger(ledger);if(e!=ESP_OK)return e;
    if(esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_IDLE)return ESP_ERR_INVALID_STATE;
    // Same initialization/store loading used by normal BLE start. No host
    // task, GAP advertising, GATT service or connection is created. SDK's
    // peer-specific delete is idempotent and removes keys plus CCCDs.
    e=nimble_port_init();if(e!=ESP_OK)return e;
    ble_store_config_init();
    // Recheck after reboot: no unknown bond may appear between acceptance
    // and teardown. No other data is erased before this boot-time check.
    e=check_known_peers(ledger);
    for(size_t i=0;i<ledger.count&&e==ESP_OK;++i){
        ble_addr_t addr{};addr.type=ledger.peers[i].type;std::memcpy(addr.val,ledger.peers[i].address,6);
        if(ble_store_util_delete_peer(&addr)!=0)e=ESP_FAIL;
    }
    if(e==ESP_OK)e=check_known_peers(BondLedger{});
    const auto cleanup=nimble_port_deinit();if(e==ESP_OK)e=cleanup;
    if(e==ESP_OK&&esp_bt_controller_get_status()!=ESP_BT_CONTROLLER_STATUS_IDLE)e=ESP_ERR_INVALID_STATE;
    // Keep ledger on any error so boot recovery repeats the same peer deletes.
    if(e==ESP_OK)e=save_ledger(BondLedger{});
    return e;
}
}
