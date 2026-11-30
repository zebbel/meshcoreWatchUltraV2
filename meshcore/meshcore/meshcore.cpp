#include "MeshCoreApp.h"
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
    esp_err_t configure_radio(const RadioConfig &config){ return detail::submit_radio(RadioOperation::configure, config); }
    esp_err_t start_radio(){ return detail::submit_radio(RadioOperation::start, {}); }
    esp_err_t stop_radio(){ return detail::submit_radio(RadioOperation::stop, {}); }
    esp_err_t restart_radio(){ return detail::submit_radio(RadioOperation::restart, {}); }
    RadioStatus get_radio_status(){ return detail::radio_status(); }
    bool get_radio_config(RadioConfig &config){
        const auto snapshot = get_radio_status();
        if(!snapshot.configured) return false;
        config = snapshot.applied;
        return true;
    }
}
