#pragma once
#include "esp_err.h"
namespace meshcore::lifecycle {
// No task or hardware dependency. Caller must be the owner. Freeze is atomic
// with command submission and returns false if accepted work is queued.
// A successful return keeps admission frozen until reboot/shutdown.
template<class Freeze,class Flush,class Irq,class Stop,class Unfreeze>
esp_err_t prepare(bool safe,Freeze freeze,Flush flush,Irq irq,Stop stop,Unfreeze unfreeze){
    if(!safe||!freeze())return ESP_ERR_INVALID_STATE;
    auto e=flush();
    if(e==ESP_OK&&irq())e=ESP_ERR_INVALID_STATE;
    if(e==ESP_OK)e=stop();
    if(e!=ESP_OK)unfreeze();
    return e;
}
}
