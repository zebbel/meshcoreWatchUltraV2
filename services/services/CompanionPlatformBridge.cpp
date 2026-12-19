#include "CompanionPlatformBridge.h"
#include "MeshCoreApp.h"
#include "PowerService.h"
#include "TimeService.h"
#include "AXP2101.h"
#include "GPSService.h"
#include "MCUTemperature.h"
#include "Scheduler.h"
#include "freertos/FreeRTOS.h"

namespace companion_platform {
    namespace {
        namespace clock=services::time_service;
        portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
        // Exactly one time request in flight. All callbacks return bounded copies.
        uint32_t serial=0, pending_ticket=0, requested_utc=0, done_ticket=0;
        esp_err_t done_result=ESP_OK;
        bool pending=false, running=false;
        uint32_t before_updates=0, running_utc=0, running_ticket=0;
        esp_err_t submit_result=ESP_OK;
        esp_err_t request(uint32_t utc,uint32_t &ticket){
            // Same supported UTC range as the TimeService/RTC.
            if(utc<946684800U||utc>4102444799U)return ESP_ERR_INVALID_ARG;
            portENTER_CRITICAL(&lock);
            if(pending||running){portEXIT_CRITICAL(&lock);return ESP_ERR_INVALID_STATE;}
            if(++serial==0)++serial;
            pending_ticket=serial;requested_utc=utc;ticket=serial;pending=true;
            portEXIT_CRITICAL(&lock);
            scheduler::wake();return ESP_OK;
        }
        bool result(uint32_t ticket,esp_err_t &out){
            portENTER_CRITICAL(&lock);const bool complete=ticket&&done_ticket==ticket;
            if(complete)out=done_result;
            portEXIT_CRITICAL(&lock);return complete;
        }
        uint16_t battery(){const auto s=hardware::axp2101::get_battery_state();return s.valid&&s.voltage_valid?s.voltage_mv:0;}
        // The authorization decision belongs to the calling entry point.
        // Local self-telemetry does not use advert/RF sharing preferences.
        meshcore::CompanionPosition read_gps_position(const meshcore::NodeSettings &settings){
            namespace gps=services::gps_service;
            // One task-safe copy with age re-evaluated at the time of this read.
            // Fail closed until Main has applied the current saved policy; an old
            // longer interval must not make a fix eligible under a new policy.
            const auto status=gps::get_status();
            if(!status.initialized||status.config.enabled!=settings.gps_enabled||
               status.config.interval_seconds!=settings.gps_interval_seconds||
               status.config.on_demand!=settings.gps_on_demand)return {};
            const auto &fix=status.position;
            if((fix.state!=gps::PositionState::live&&fix.state!=gps::PositionState::cached)||
               fix.age_us<0||fix.latitude_e7<-900000000||fix.latitude_e7>900000000||
               fix.longitude_e7<-1800000000||fix.longitude_e7>1800000000){
                // This callback may run in MeshCore's task. Queue only; the
                // current response omits location instead of waiting for GPS.
                if(settings.gps_enabled && settings.gps_on_demand &&
                   status.effective_mode==gps::Mode::on_demand && !status.position_requested)
                    (void)gps::request_position();
                return {};
            }
            return {true,fix.altitude_valid,fix.latitude_e7/10,fix.longitude_e7/10,
                    fix.altitude_valid?fix.altitude_msl_mm:0};
        }
        meshcore::CompanionPosition position(const meshcore::NodeSettings &settings){
            // Keep the existing fail-closed RF/advert path separate.
            if(!settings.share_position||!settings.gps_source)return {};
            return read_gps_position(settings);
        }
        esp_err_t gps_status(meshcore::GpsCliStatus &out){
            namespace gps=services::gps_service;
            using Status=meshcore::GpsCliStatus;
            const auto s=gps::get_status();
            if(!s.initialized)return ESP_ERR_INVALID_STATE;
            Status result{};
            result.enabled=s.config.enabled;result.interval_seconds=s.config.interval_seconds;
            result.timeout_seconds=s.config.timeout_seconds;result.on_demand=s.config.on_demand;result.streaming=s.receiver_streaming;
            result.powered=s.powered;result.power_known=s.power_known;
            result.position_requested=s.position_requested;result.continuous_requested=s.continuous_requested;
            result.active_consumers=s.active_consumers;
            switch(s.phase){
                case gps::Phase::disabled:result.phase=Status::Phase::disabled;break;
                case gps::Phase::waiting:result.phase=Status::Phase::waiting;break;
                case gps::Phase::acquiring:result.phase=Status::Phase::acquiring;break;
                case gps::Phase::tracking:result.phase=Status::Phase::tracking;break;
                case gps::Phase::releasing:result.phase=Status::Phase::releasing;break;
            }
            const auto &p=s.position;
            switch(p.state){
                case gps::PositionState::unavailable:result.fix=Status::Fix::unavailable;break;
                case gps::PositionState::live:result.fix=Status::Fix::live;break;
                case gps::PositionState::cached:result.fix=Status::Fix::cached;break;
                case gps::PositionState::stale:result.fix=Status::Fix::stale;break;
            }
            result.satellites=p.satellites;result.age_us=p.age_us;
            // Never provide stale coordinates in the CLI bridge. The existing
            // select_position() path remains separately permission-gated.
            if(result.fix==Status::Fix::live||result.fix==Status::Fix::cached){
                result.latitude_e7=p.latitude_e7;result.longitude_e7=p.longitude_e7;
            }
            out=result;return ESP_OK;
        }
        bool temperature(float &out){return hardware::mcu_temperature::read_celsius(out)==ESP_OK;}
    }
    meshcore::CompanionPlatform callbacks(){
        return {clock::read_utc,request,result,battery,position,temperature,services::power_service::request_shutdown,
            gps_status,services::gps_service::request_position,clock::request_sync,read_gps_position};
    }
    void before_time_service(){
        portENTER_CRITICAL(&lock);
        const bool start=pending&&!running;
        if(start){running=true;pending=false;running_utc=requested_utc;running_ticket=pending_ticket;}
        portEXIT_CRITICAL(&lock);
        if(start){before_updates=clock::get_status().external_updates;submit_result=clock::synchronize_from_phone(running_utc);}
    }
    void after_time_service(){
        // Main is the only writer of running_* and calls this after its regular
        // TimeService pass; no polling or additional hardware clock access.
        portENTER_CRITICAL(&lock);const bool complete=running;portEXIT_CRITICAL(&lock);
        if(!complete)return;
        const auto status=clock::get_status();
        const bool applied=status.external_updates!=before_updates&&status.source==clock::Source::smartphone&&status.last_external_sync_utc==running_utc;
        const auto err=submit_result!=ESP_OK?submit_result:applied?ESP_OK:ESP_FAIL;
        portENTER_CRITICAL(&lock);done_ticket=running_ticket;done_result=err;running=false;portEXIT_CRITICAL(&lock);
        meshcore::notify_companion_platform();
    }
}
