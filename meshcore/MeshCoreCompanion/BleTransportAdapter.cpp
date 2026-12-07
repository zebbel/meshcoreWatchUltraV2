#include "BleTransportAdapter.h"
#include "DevicePreferences.h"
namespace meshcore {
    namespace ble=hardware::bluetooth;
    namespace {
        constexpr char consumer[]="MeshCoreCompanion";
        constexpr ble::Uuids uuids={
            {0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x01,0x00,0x40,0x6e},
            {0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x02,0x00,0x40,0x6e},
            {0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x03,0x00,0x40,0x6e}};
    }
    esp_err_t BleTransportAdapter::start(const uint8_t key[32],Wake wake,uint32_t pin,const char *configured_name){
        if(!key)return ESP_ERR_INVALID_ARG;
        if(registered_&&ble::get_transport_status(consumer).active)return ESP_ERR_INVALID_STATE;
        if(!registered_){
            char name[storage::ble_name_capacity]{};
            if(!storage::resolve_ble_name(name,configured_name,key))return ESP_ERR_INVALID_ARG;
            auto err=ble::configure({name,pin});
            if(err==ESP_OK)err=ble::register_transport({consumer,uuids,wake});
            if(err!=ESP_OK)return err;
            registered_=true;
        }
        return ble::request(consumer);
    }
    esp_err_t BleTransportAdapter::stop(){return registered_?ble::release(consumer):ESP_ERR_INVALID_STATE;}
    BleTransportAdapter::Link BleTransportAdapter::snapshot() const{
        Link out{};if(!registered_)return out;
        const auto link=ble::get_link_snapshot(consumer);const auto &transport=link.transport;
        out.active=transport.active;out.fault=link.state==ble::State::fault;
        out.advertising=transport.active&&link.state==ble::State::advertising;
        out.connected=transport.active&&(link.state==ble::State::connected||link.state==ble::State::authenticated);
        out.authenticated=transport.active&&link.authenticated&&link.encrypted;
        out.ready=transport.ready;out.mtu=transport.mtu;
        out.connection_generation=link.connection_generation;out.session_generation=transport.session_generation;
        out.tx_failed=transport.tx_failed;out.tx_submitted=transport.tx_submitted;
        return out;
    }
    bool BleTransportAdapter::receive(uint32_t generation,Frame &frame){return registered_&&ble::receive_for_session(consumer,generation,frame);}
    esp_err_t BleTransportAdapter::send(uint32_t generation,const uint8_t *data,size_t length){return registered_?ble::send_for_session(consumer,generation,data,length):ESP_ERR_INVALID_STATE;}
}
