#pragma once
#include "BluetoothTransport.h"
#include "FrameQueue.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "nimble/nimble_npl.h"
namespace hardware::bluetooth::detail {
    struct Slot {
        char name[max_name_length+1]{};
        Uuids uuids{};
        Wake wake=nullptr;
        bool active=false, subscribed=false;
        uint16_t tx_handle=0;
        uint32_t failed=0, submitted=0, session_generation=0;
        unsigned retries=0;
        Ring rx,tx;
        ble_uuid128_t service_uuid{},rx_uuid{},tx_uuid{};
        ble_gatt_chr_def chars[3]{};
    };
    extern Slot slots[max_consumers];
    extern Status status;
    extern uint16_t connection;
    extern bool host_ready;
    extern bool accepting;
    constexpr uint16_t no_connection=0xffff;
    // Data mutex never held around calls into NimBLE that can invoke callbacks.
    struct Guard { SemaphoreHandle_t m; bool held; Guard(); ~Guard(); Guard(const Guard&)=delete; };
    struct TxGuard { SemaphoreHandle_t m; bool held; TxGuard(); ~TxGuard(); TxGuard(const TxGuard&)=delete; };
    struct LifecycleGuard { SemaphoreHandle_t m; bool held; LifecycleGuard(); ~LifecycleGuard(); LifecycleGuard(const LifecycleGuard&)=delete; };
    Slot *find(const char *name);
    bool valid_name(const char *name);
    // Called with lifecycle guard held and host off; never hold data mutex
    // across this persistent scope update.
    esp_err_t note_bond_scope(const char *consumer);
    void notify(Slot &s);
    void notify_all();
    void clear_frames(Slot &s);
    void reset_link();
    esp_err_t register_gatt();
    esp_err_t init_tx();
    void kick_tx(); // lifecycle-safe: called with data mutex held
    esp_err_t deinit_tx_event(); // after host exit or before host launch
    esp_err_t stop_tx(); // host context, or before host creation on startup failure
}
