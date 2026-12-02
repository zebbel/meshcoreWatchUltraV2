#pragma once
#include <cmath>
#include <stdint.h>
namespace meshcore::engine {
// Pinned companion RX score formula, with a bounded conversion before casting.
// Dispatcher already caps delayed inbound packets at 32 seconds.
inline int receive_delay(uint32_t base_milli,float score,uint32_t airtime){
    if(!base_milli||!airtime||!std::isfinite(score))return 0;
    const double delay=(std::pow(double(base_milli)/1000.0,0.85-double(score))-1.0)*double(airtime);
    if(!(delay>0))return 0;
    return delay>=32000.0?32000:int(delay);
}
}
