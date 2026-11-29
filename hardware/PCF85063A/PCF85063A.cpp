#include "PCF85063A.h"
#include "Board.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include <ctime>

namespace hardware::rtc {
    namespace {
        constexpr const char *tag = "PCF85063A";
        constexpr uint8_t address = 0x51, control = 0x00, calendar = 0x04;
        constexpr uint8_t stop = 0x20, mode12 = 0x02, os = 0x80;
        constexpr int timeout_ms = 100;
        StaticSemaphore_t storage{};
        portMUX_TYPE creation_gate = portMUX_INITIALIZER_UNLOCKED;
        SemaphoreHandle_t mutex = nullptr;
        i2c_master_dev_handle_t device = nullptr;
        bool available = false;
        // A partial/uncertain write cannot be trusted until a verified write.
        bool uncertain_write = false;
        SemaphoreHandle_t get_mutex(){
            portENTER_CRITICAL(&creation_gate);
            if(!mutex) mutex = xSemaphoreCreateMutexStatic(&storage);
            auto result = mutex;
            portEXIT_CRITICAL(&creation_gate);
            return result;
        }
        struct Guard {
            SemaphoreHandle_t handle = get_mutex();
            bool held = handle && xSemaphoreTake(handle, portMAX_DELAY) == pdTRUE;
            ~Guard(){ if(held) xSemaphoreGive(handle); }
            Guard() = default;
            Guard(const Guard &) = delete;
            Guard &operator=(const Guard &) = delete;
        };
        esp_err_t read(uint8_t reg, uint8_t *data, size_t n){
            return i2c_master_transmit_receive(device, &reg, 1, data, n, timeout_ms);
        }
        esp_err_t write(const uint8_t *data, size_t n){
            return i2c_master_transmit(device, data, n, timeout_ms);
        }
        esp_err_t set_control(uint8_t value){
            const uint8_t data[] = {control, value};
            return write(data, sizeof(data));
        }
        bool bcd(uint8_t raw, uint8_t mask, unsigned &value){
            const unsigned v = raw & mask;
            if((v & 15U)>9U || (v>>4)>9U) return false;
            value = (v>>4)*10U+(v&15U);
            return true;
        }
        uint8_t encode(unsigned v){ return static_cast<uint8_t>((v/10U)*16U+v%10U); }
        bool leap(unsigned y){ return y%4U==0 && (y%100U!=0 || y%400U==0); }
        unsigned month_days(unsigned y,unsigned m){
            constexpr unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};
            return days[m-1]+(m==2 && leap(y)?1U:0U);
        }
        // Called with mutex held. Calendar registers read in one burst.
        esp_err_t snapshot(Status &status, uint32_t &utc, bool verify_write=false){
            uint8_t ctrl=0, regs[7]{};
            auto err=read(control,&ctrl,1);
            if(err==ESP_OK) err=read(calendar,regs,sizeof(regs));
            if(err!=ESP_OK) return err;
            status={bool(regs[0]&os),bool(ctrl&stop),false};
            if(status.oscillator_stopped || status.clock_stopped || (uncertain_write && !verify_write)) return ESP_OK;
            unsigned s=0,m=0,h=0,d=0,w=0,mon=0,y=0;
            if(!bcd(regs[0],0x7f,s)||!bcd(regs[1],0x7f,m)||!bcd(regs[2],ctrl&mode12?0x1f:0x3f,h)||
               !bcd(regs[3],0x3f,d)||!bcd(regs[4],0x07,w)||!bcd(regs[5],0x1f,mon)||!bcd(regs[6],0xff,y)) return ESP_OK;
            if(ctrl&mode12){ if(h<1||h>12) return ESP_OK; h=h%12+((regs[2]&0x20)?12:0); }
            y+=2000;
            if(s>59||m>59||h>23||w>6||mon<1||mon>12||d<1||d>month_days(y,mon)) return ESP_OK;
            uint64_t days=0;
            for(unsigned yr=2000;yr<y;++yr) days+=leap(yr)?366:365;
            for(unsigned mo=1;mo<mon;++mo) days+=month_days(y,mo);
            days+=d-1;
            utc=static_cast<uint32_t>(min_utc+days*86400ULL+h*3600ULL+m*60ULL+s);
            status.calendar_valid=true;
            return ESP_OK;
        }
        esp_err_t unregister_device(){
            available=false;
            if(!device) return ESP_OK;
            auto err=i2c_master_bus_rm_device(device);
            if(err==ESP_OK) device=nullptr;
            else ESP_LOGE(tag,"I2C unregister failed: %s",esp_err_to_name(err));
            return err;
        }
    }
    esp_err_t init(){
        Guard g;
        if(!g.held) return ESP_ERR_NO_MEM;
        if(available) return ESP_OK;
        if(device) return ESP_ERR_INVALID_STATE; // retry shutdown first
        if(!board::i2c_bus()) return ESP_ERR_INVALID_STATE;
        i2c_device_config_t cfg{};
        cfg.dev_addr_length=I2C_ADDR_BIT_LEN_7;
        cfg.device_address=address;
        cfg.scl_speed_hz=100000;
        auto err=i2c_master_bus_add_device(board::i2c_bus(),&cfg,&device);
        if(err!=ESP_OK) return err;
        Status status{}; uint32_t utc=0;
        err=snapshot(status,utc);
        if(err!=ESP_OK){ unregister_device(); return err; }
        available=true;
        ESP_LOGI(tag,"RTC accessible at 0x51; calendar %s",status.calendar_valid?"valid":"invalid");
        return ESP_OK;
    }
    esp_err_t shutdown(){ Guard g; return g.held?unregister_device():ESP_ERR_NO_MEM; }
    bool is_available(){ Guard g; return g.held && available; }
    esp_err_t get_status(Status &status){
        Guard g; if(!g.held||!available) return ESP_ERR_INVALID_STATE;
        Status value{}; uint32_t utc=0;
        auto err=snapshot(value,utc); if(err==ESP_OK) status=value; return err;
    }
    esp_err_t read_utc(uint32_t &unix_seconds){
        Guard g; if(!g.held||!available) return ESP_ERR_INVALID_STATE;
        Status status{}; uint32_t utc=0;
        auto err=snapshot(status,utc);
        if(err!=ESP_OK) return err;
        if(!status.calendar_valid) return ESP_ERR_INVALID_STATE;
        unix_seconds=utc; return ESP_OK;
    }
    esp_err_t write_utc(uint32_t unix_seconds){
        if(unix_seconds<min_utc||unix_seconds>max_utc) return ESP_ERR_INVALID_ARG;
        const time_t raw=static_cast<time_t>(unix_seconds);
        struct tm utc{};
        if(!gmtime_r(&raw,&utc)) return ESP_ERR_INVALID_ARG;
        Guard g; if(!g.held||!available) return ESP_ERR_INVALID_STATE;
        uint8_t ctrl=0;
        auto err=read(control,&ctrl,1); if(err!=ESP_OK) return err;
        // Preserve unrelated configuration, never issue the software reset command.
        const uint8_t running=static_cast<uint8_t>(ctrl & ~(stop|mode12|0x10U));
        uncertain_write=true;
        err=set_control(static_cast<uint8_t>(running|stop));
        const uint8_t data[]={calendar,encode(utc.tm_sec),encode(utc.tm_min),encode(utc.tm_hour),encode(utc.tm_mday),encode(utc.tm_wday),encode(utc.tm_mon+1),encode((utc.tm_year+1900)%100)};
        if(err==ESP_OK) err=write(data,sizeof(data));
        // Even a failed STOP transaction may have reached the chip.
        const auto restart=set_control(running);
        if(restart!=ESP_OK) ESP_LOGE(tag,"RTC restart failed: %s",esp_err_to_name(restart));
        if(err!=ESP_OK) return err;
        if(restart!=ESP_OK) return restart;
        Status status{}; uint32_t verified=0;
        err=snapshot(status,verified,true);
        if(err!=ESP_OK) return err;
        if(!status.calendar_valid||verified<unix_seconds||uint64_t(verified)>uint64_t(unix_seconds)+1) return ESP_ERR_INVALID_RESPONSE;
        uncertain_write=false;
        return ESP_OK;
    }
}
