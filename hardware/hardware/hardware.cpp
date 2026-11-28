#include "hardware.h"
#include "System.h"
#include "NVS.h"
#include "Board.h"
#include "AXP2101.h"
#include "XL9555.h"
#include "Startup.h"

#include "esp_log.h"

#ifdef HARDWARE_VERIFICATION_ENABLED
namespace hardware::verification { void loop(); }
#endif

namespace hardware {
    void init(){
        system::init();
        nvs::init();
        board::init();
        axp2101::init();
        xl9555::init();
        ESP_LOGI("hardware", "Foundation initialized");
    }

    void loop(){
        if(!startup::is_ready()) return;
        axp2101::loop();
#ifdef HARDWARE_VERIFICATION_ENABLED
        verification::loop();
#endif
    }
}
