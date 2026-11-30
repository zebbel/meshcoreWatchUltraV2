#pragma once
#include "BluetoothTransport.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "nimble/nimble_npl.h"
namespace hardware::bluetooth::detail {
    struct Ring {
        Frame frames[queue_capacity]{};
        size_t head=0, count=0;
        void clear(){head=count=0;}
        bool push(const Frame &f){if(count==queue_capacity)return false;frames[(head+count)%queue_capacity]=f;++count;return true;}
        Frame &front(){return frames[head];}
        void pop(){if(count){head=(head+1)%queue_capacity;--count;}}
    };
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
