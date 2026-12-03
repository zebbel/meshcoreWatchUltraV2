#include "watch_ui.h"
#include "LvglPort.h"
#include "esp_log.h"

namespace watch_ui {
    void init(){
        const esp_err_t err = lvgl_port::init();
        if (err != ESP_OK) {
            ESP_LOGE("watch_ui", "LVGL foundation unavailable: %s; continuing headless", esp_err_to_name(err));
        }
        ESP_LOGI("watch_ui", "Foundation initialized");
    }

    // Stage 6.6 will own rendering, input and scheduling. No polling here.
    void loop(){}
}
