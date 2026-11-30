#include "core.h"
#include "hardware.h"
#include "MeshCoreApp.h"
#include "services.h"
#include "watch_ui.h"

extern "C" void app_main(){
    core::init();
    hardware::init();
    meshcore::init();
    services::init();
    watch_ui::init();

    while(true){
        hardware::loop();
        meshcore::loop();
        services::loop();
        watch_ui::loop();
        core::loop();
    }
}
