#include "MCUTemperature.h"
#include "driver/temperature_sensor.h"
#include "esp_log.h"
#include <cmath>

namespace hardware::mcu_temperature {
    namespace {
        // If teardown is uncertain, retain the SDK handle and latch the fault;
        // never allocate another sensor instance or silently leak on retries.
        temperature_sensor_handle_t retained=nullptr;
        esp_err_t fault=ESP_OK;
    }
    esp_err_t read_celsius(float &out){
        if(fault!=ESP_OK)return fault;
        const temperature_sensor_config_t config=TEMPERATURE_SENSOR_CONFIG_DEFAULT(10,80);
        auto err=temperature_sensor_install(&config,&retained);
        if(err!=ESP_OK)return err;
        const auto enable=temperature_sensor_enable(retained);
        float value=0;
        err=enable;
        if(enable==ESP_OK){
            err=temperature_sensor_get_celsius(retained,&value);
            fault=temperature_sensor_disable(retained);
        }
        if(fault==ESP_OK){
            fault=temperature_sensor_uninstall(retained);
            if(fault==ESP_OK)retained=nullptr;
        }
        if(fault!=ESP_OK){ESP_LOGW("MCUTemperature","Cleanup failed: %s",esp_err_to_name(fault));return fault;}
        if(err==ESP_OK){if(!std::isfinite(value))return ESP_FAIL;out=value;}
        return err;
    }
}
