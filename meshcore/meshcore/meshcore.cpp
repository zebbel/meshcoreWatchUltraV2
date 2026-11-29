#include "meshcore.h"
#include "MeshCoreTask.h"
#include "esp_log.h"

namespace meshcore {
    void init(){
        detail::init_task();
        ESP_LOGI("meshcore", "Foundation initialized");
    }
    void loop(){}
    Status get_status(){ return detail::task_status(); }
    bool is_ready(){ return get_status().state == State::ready; }
}
