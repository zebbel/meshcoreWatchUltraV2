#include "services.h"
#include "TimeService.h"
#include "GPSService.h"
#include "PowerService.h"
#include "USBStorageService.h"
#include "SleepDiagnosticsService.h"
#include "MeshCoreApp.h"
#include "CompanionPlatformBridge.h"
#include "esp_log.h"
#include "Startup.h"

namespace services {
    namespace {
        // Persisted acquisition policy is owned by MeshCore. Read a value copy
        // on normal Main passes, then forward only changes. No event dependency,
        // hardware call, or callback into Services while the owner holds its lock.
        static_assert(meshcore::default_gps_interval_seconds==gps_service::default_interval_seconds);
        static_assert(meshcore::max_gps_interval_seconds==gps_service::max_interval_seconds);
        static_assert(meshcore::default_gps_timeout_seconds==gps_service::default_timeout_seconds);
        static_assert(meshcore::min_gps_timeout_seconds==gps_service::min_timeout_seconds);
        static_assert(meshcore::max_gps_timeout_seconds==gps_service::max_timeout_seconds);
        bool policy_available=false;
        gps_service::Config forwarded{};
        void apply_gps_preferences(){
            if(!startup::is_ready())return;
            meshcore::NodeSettings settings{};
            const bool available=meshcore::get_settings(settings);
            const gps_service::Config desired{available&&settings.gps_enabled,settings.gps_interval_seconds,settings.gps_timeout_seconds,settings.gps_on_demand};
            if(available==policy_available && desired.enabled==forwarded.enabled &&
               desired.interval_seconds==forwarded.interval_seconds && desired.timeout_seconds==forwarded.timeout_seconds && desired.on_demand==forwarded.on_demand)return;
            const auto err=gps_service::configure(desired);
            if(err==ESP_OK){forwarded=desired;policy_available=available;}
            else ESP_LOGW("services","GPS preferences unavailable: %s",esp_err_to_name(err));
        }
    }
    void init(){
        time_service::init();
        gps_service::init();
        power_service::init();
        usb_storage_service::init();
        sleep_diagnostics_service::init();
        const auto err=meshcore::configure_companion_platform(companion_platform::callbacks());
        if(err!=ESP_OK)ESP_LOGW("services","MeshCore platform binding unavailable: %s",esp_err_to_name(err));
        ESP_LOGI("services", "Foundation initialized");
    }
    void loop(){
        companion_platform::before_time_service();
        time_service::loop();
        companion_platform::after_time_service();
        apply_gps_preferences();
        gps_service::loop();
        power_service::loop();
        usb_storage_service::loop();
        sleep_diagnostics_service::loop();
    }
}
