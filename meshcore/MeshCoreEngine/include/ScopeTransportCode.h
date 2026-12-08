#pragma once
#include <SHA256.h>
#include "NativeWire.h"
#include <stddef.h>
#include <stdint.h>

namespace meshcore::engine {
    // Same operation as pinned upstream TransportKey::calcTransportCode,
    // without importing Arduino-dependent TransportKeyStore. Wire is LE.
    inline uint16_t scope_transport_code(const uint8_t key[16],uint8_t type,const uint8_t *payload,size_t length){
        SHA256 sha;sha.resetHMAC(key,16);sha.update(&type,1);sha.update(payload,length);
        uint8_t bytes[2]{};sha.finalizeHMAC(key,16,bytes,sizeof(bytes));
        const uint16_t code=native_wire::get16(bytes);
        return code==0?1:code==0xffff?0xfffe:code;
    }
}
