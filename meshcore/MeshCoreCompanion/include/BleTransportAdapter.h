#pragma once
#include "BluetoothTransport.h"
#include <stdint.h>
#include <stddef.h>
namespace meshcore {
    class BleTransportAdapter {
    public:
        using Frame=hardware::bluetooth::Frame;
        using Wake=hardware::bluetooth::Wake;
        struct Link {
            bool active=false,advertising=false,connected=false,authenticated=false,ready=false,fault=false;
            uint16_t mtu=23;
            uint32_t connection_generation=0,session_generation=0,tx_failed=0,tx_submitted=0;
        };
        esp_err_t start(const uint8_t public_key[32],Wake wake,uint32_t pin=0,const char *configured_name="");
        esp_err_t stop();
        Link snapshot() const;
        bool receive(uint32_t generation,Frame &frame);
        esp_err_t send(uint32_t generation,const uint8_t *data,size_t length);
    private:
        bool registered_=false;
    };
}
