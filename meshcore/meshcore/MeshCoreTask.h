#pragma once
#include "MeshCoreApp.h"
namespace meshcore::detail {
    void init_task();
    Status task_status();
    esp_err_t submit_radio(RadioOperation operation, const RadioConfig &config);
    RadioStatus radio_status();
}
