#include "SD.h"
#include "Board.h"
#include "AXP2101.h"
#include "XL9555.h"
#include "driver/sdspi_host.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "PowerLockDiagnostics.h"
#include "sdkconfig.h"
#if !CONFIG_PM_ENABLE
#error "SD requires the production power-management configuration"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>

namespace hardware::sd {
    namespace {
        constexpr const char *tag = "SD";
        constexpr uint32_t wait_ms = 10000;
        constexpr int clock_khz = 10000;
        StaticSemaphore_t mutex_storage{};
        // Construct once, including concurrent first callers. Creation of a
        // static FreeRTOS mutex allocates no heap and does not block.
        portMUX_TYPE creation_gate = portMUX_INITIALIZER_UNLOCKED;
        SemaphoreHandle_t mutex = nullptr;
        char consumers[max_consumers][max_consumer_name + 1]{};
        std::atomic<State> state{State::off};
        sdmmc_card_t *card = nullptr;
        constexpr uint32_t raw_sector_size = 512;
        constexpr uint32_t raw_read_chunk = 8; // Board SPI2 max_transfer_sz = 4096.
        char raw_owner[max_consumer_name + 1]{};
        sdmmc_card_t raw_card{};
        sdspi_dev_handle_t raw_handle = -1;
        bool raw_write_uncertain = false;
        bool terminal_fault = false;
        size_t depth = 0;
        int session_consumer = -1;
        esp_pm_lock_handle_t pm_lock = nullptr;
        TickType_t ticks(uint32_t ms){
            // Round up without overflowing the 32-bit millisecond input.
            const uint64_t n = (uint64_t(ms) * configTICK_RATE_HZ + 999) / 1000;
            return static_cast<TickType_t>(n >= portMAX_DELAY ? portMAX_DELAY - 1 : n);
        }
        SemaphoreHandle_t get_mutex(){
            portENTER_CRITICAL(&creation_gate);
            if(!mutex) mutex = xSemaphoreCreateRecursiveMutexStatic(&mutex_storage);
            auto result = mutex;
            portEXIT_CRITICAL(&creation_gate);
            return result;
        }
        struct Guard {
            SemaphoreHandle_t handle;
            bool held;
            explicit Guard(TickType_t timeout = portMAX_DELAY): handle(get_mutex()), held(handle && xSemaphoreTakeRecursive(handle, timeout) == pdTRUE) {}
            ~Guard(){ if(held) xSemaphoreGiveRecursive(handle); }
            Guard(const Guard &) = delete;
            Guard &operator=(const Guard &) = delete;
        };
        bool valid(const char *name){
            return name && name[0] && strnlen(name, max_consumer_name + 1) <= max_consumer_name;
        }
        int find(const char *name){
            for(size_t i=0; i<max_consumers; ++i) if(consumers[i][0] && std::strcmp(consumers[i], name)==0) return static_cast<int>(i);
            return -1;
        }
        int free_slot(){
            for(size_t i=0; i<max_consumers; ++i) if(!consumers[i][0]) return static_cast<int>(i);
            return -1;
        }
        size_t count(){ size_t n=0; for(auto &name: consumers) if(name[0]) ++n; return n; }
        void fatal_cleanup(esp_err_t err){
            terminal_fault = true;
            state.store(State::fault);
            ESP_LOGE(tag, "Cleanup uncertain (%s); reboot required", esp_err_to_name(err));
        }
        void raw_fault(esp_err_t err){
            state.store(State::fault);
            ESP_LOGE(tag, "Raw SD access stopped (%s); release required", esp_err_to_name(err));
        }
        // Must hold SD mutex. An I2C error is not proof of card removal,
        // but raw access fails closed if card presence cannot be verified.
        esp_err_t probe(bool &inserted){
            auto err = xl9555::is_sd_inserted(inserted);
            if(state.load()==State::raw && (err!=ESP_OK || !inserted)) raw_fault(err!=ESP_OK ? err : ESP_ERR_NOT_FOUND);
            if(err == ESP_OK && !inserted && state.load()==State::mounted){
                state.store(State::fault);
                ESP_LOGE(tag, "Card removed; release all consumers before requesting again");
            }
            return err;
        }
        esp_err_t check_mounted(){
            if(state.load()!=State::mounted) return ESP_ERR_INVALID_STATE;
            bool inserted=false;
            auto err=probe(inserted);
            return err!=ESP_OK ? err : inserted ? ESP_OK : ESP_ERR_NOT_FOUND;
        }
        esp_err_t acquire_pm(){
            if(!pm_lock){
                auto err=esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "sd-active", &pm_lock);
                if(err!=ESP_OK) return err;
            }
            return power_lock_diagnostics::acquire(pm_lock, power_lock_diagnostics::Id::sd_active);
        }
        void release_pm(){
            if(power_lock_diagnostics::release(pm_lock, power_lock_diagnostics::Id::sd_active)!=ESP_OK) std::abort();
        }
        // Lock order: SD mutex -> PM lock -> Board gate -> SDK bus lock.
        esp_err_t acquire_bus(TickType_t timeout){
            auto err=acquire_pm();
            if(err!=ESP_OK) return err;
            if(!board::spi_lock(timeout)){ release_pm(); return ESP_ERR_TIMEOUT; }
            return ESP_OK;
        }
        void release_bus(){ board::spi_unlock(); release_pm(); }
        struct Bus {
            esp_err_t error;
            explicit Bus(TickType_t timeout): error(acquire_bus(timeout)) {}
            ~Bus(){ if(error==ESP_OK) release_bus(); }
        };
        // Restore deselected CS before powering down, without changing shared pins.
        esp_err_t idle_cs(bool output){
            auto err=gpio_reset_pin(board::pins::sd_cs);
            if(err==ESP_OK) err=gpio_set_pull_mode(board::pins::sd_cs, GPIO_PULLUP_ONLY);
            if(err==ESP_OK) err=gpio_set_level(board::pins::sd_cs, 1);
            if(err==ESP_OK && output) err=gpio_set_direction(board::pins::sd_cs, GPIO_MODE_OUTPUT);
            return err;
        }
        esp_err_t power_off(){
            auto err=idle_cs(true);
            if(err==ESP_OK) err=axp2101::set_power(axp2101::Rail::sd,false);
            if(err==ESP_OK){
                vTaskDelay(ticks(2)); state.store(State::off);
            }
            else fatal_cleanup(err);
            return err;
        }
        esp_err_t power_on(){
            auto err=idle_cs(false);
            if(err==ESP_OK) err=axp2101::set_power(axp2101::Rail::sd,true);
            if(err==ESP_OK) vTaskDelay(ticks(15));
            return err;
        }
        // Caller holds both locks. SDK owns mounted card descriptor and SDSPI device.
        esp_err_t mount_card(){
            state.store(State::mounting);
            auto err=power_on();
            if(err==ESP_OK){
                sdmmc_host_t host=SDSPI_HOST_DEFAULT();
                host.slot=board::spi_host();
                host.max_freq_khz=clock_khz;
                sdspi_device_config_t slot=SDSPI_DEVICE_CONFIG_DEFAULT();
                slot.host_id=board::spi_host();
                slot.gpio_cs=board::pins::sd_cs;
                esp_vfs_fat_mount_config_t cfg{};
                cfg.format_if_mount_failed=false;
                cfg.max_files=8;
                cfg.allocation_unit_size=4096;
                err=esp_vfs_fat_sdspi_mount(mount_point,&host,&slot,&cfg,&card);
            }
            if(err!=ESP_OK){
                ESP_LOGE(tag,"Mount failed: %s",esp_err_to_name(err));
                card=nullptr; // SDK convenience mount rolls back its own resources on failure.
                auto cleanup=power_off();
                return cleanup==ESP_OK ? err : cleanup;
            }
            state.store(State::mounted);
            return ESP_OK;
        }
        esp_err_t unmount_card(){
            state.store(State::unmounting);
            // V1 verified workaround for SDK GPIO21 reservation on unmount.
            // No file handles remain and no further SD transfers are permitted.
            auto err=idle_cs(true);
            if(err!=ESP_OK){ fatal_cleanup(err); return err; }
            err=esp_vfs_fat_sdcard_unmount(mount_point,card);
            card=nullptr; // Do not retry using a potentially freed SDK pointer.
            if(err!=ESP_OK){ fatal_cleanup(err); return err; }
            return power_off();
        }

        // Raw resources are owned by this driver, not VFS. Never free SPI2 or
        // globally deinitialize SDSPI: only remove our own device.
        esp_err_t close_raw_card(){
            state.store(State::unmounting);
            if(raw_handle!=-1){
                auto err=sdmmc_card_deinit(&raw_card);
                // Same GPIO21 reservation workaround as the filesystem path.
                if(err==ESP_OK) err=idle_cs(true);
                if(err==ESP_OK) err=sdspi_host_remove_device(raw_handle);
                if(err!=ESP_OK){ fatal_cleanup(err); return err; }
                raw_handle=-1;
            }
            raw_card={};
            raw_write_uncertain=false;
            return power_off();
        }
        esp_err_t open_raw_card(){
            state.store(State::mounting);
            auto err=power_on();
            if(err==ESP_OK) err=sdspi_host_init();
            if(err==ESP_OK){
                sdspi_device_config_t slot=SDSPI_DEVICE_CONFIG_DEFAULT();
                slot.host_id=board::spi_host();
                slot.gpio_cs=board::pins::sd_cs;
                sdspi_dev_handle_t handle=-1;
                err=sdspi_host_init_device(&slot,&handle);
                if(err==ESP_OK){
                    raw_handle=handle;
                    sdmmc_host_t host=SDSPI_HOST_DEFAULT();
                    host.slot=raw_handle;
                    host.max_freq_khz=clock_khz;
                    raw_card={};
                    err=sdmmc_card_init(&host,&raw_card);
                }
            }
            if(err==ESP_OK && (!raw_card.is_mem || raw_card.csd.sector_size!=static_cast<int>(raw_sector_size) || raw_card.csd.capacity<=0)) err=ESP_ERR_INVALID_SIZE;
            bool inserted=false;
            if(err==ESP_OK){
                err=probe(inserted);
                if(err==ESP_OK && !inserted) err=ESP_ERR_NOT_FOUND;
            }
            if(err!=ESP_OK){
                ESP_LOGE(tag,"Raw SD initialization failed: %s",esp_err_to_name(err));
                const auto cleanup=close_raw_card();
                return cleanup==ESP_OK ? err : cleanup;
            }
            state.store(State::raw);
            return ESP_OK;
        }
        bool owns_raw(const char *name){ return raw_owner[0] && std::strcmp(raw_owner,name)==0; }

        esp_err_t raw_transfer(const char *name,uint32_t sector,uint32_t sectors,uint8_t *dest,const uint8_t *src){
            if(!valid(name) || (!dest && !src) || !sectors) return ESP_ERR_INVALID_ARG;
            Guard guard(ticks(wait_ms));
            if(!guard.held) return ESP_ERR_TIMEOUT;
            if(!owns_raw(name) || state.load()!=State::raw) return ESP_ERR_INVALID_STATE;
            const auto capacity=static_cast<uint32_t>(raw_card.csd.capacity);
            if(sector>=capacity || sectors>capacity-sector || sectors>SIZE_MAX/raw_sector_size) return ESP_ERR_INVALID_SIZE;

            for(uint32_t done=0; done<sectors;){
                Bus bus(ticks(wait_ms));
                if(bus.error!=ESP_OK){
                    if(done) raw_fault(bus.error);
                    return bus.error;
                }
                bool inserted=false;
                auto err=probe(inserted);
                if(err!=ESP_OK || !inserted) return err!=ESP_OK ? err : ESP_ERR_NOT_FOUND;

                // IDF 6.1.1's multi-block write error path can replace the
                // original error with a successful ACMD22 status query.
                const uint32_t chunk=src ? 1 : std::min(raw_read_chunk,sectors-done);
                const size_t offset=static_cast<size_t>(done)*raw_sector_size;
                err=src ? sdmmc_write_sectors(&raw_card,src+offset,sector+done,chunk) : sdmmc_read_sectors(&raw_card,dest+offset,sector+done,chunk);
                if(err!=ESP_OK){
                    raw_write_uncertain=src!=nullptr;
                    raw_fault(err);
                    return err;
                }
                done+=chunk;
            }
            return ESP_OK;
        }
    }

    esp_err_t request(const char *name){
        if(!valid(name)) return ESP_ERR_INVALID_ARG;
        Guard guard(ticks(wait_ms));
        if(!guard.held) return ESP_ERR_TIMEOUT;
        if(depth || find(name)>=0){ ESP_LOGE(tag,"Duplicate request or active session: %s",name); return ESP_ERR_INVALID_STATE; }
        if(terminal_fault || state.load()==State::fault || state.load()==State::raw) return ESP_ERR_INVALID_STATE;
        int slot=free_slot();
        if(slot<0){ ESP_LOGE(tag,"Consumer registry full: %s",name); return ESP_ERR_NO_MEM; }
        bool inserted=false;
        auto err=probe(inserted);
        if(err!=ESP_OK) return err;
        if(!inserted) return ESP_ERR_NOT_FOUND;
        if(count()==0){
            if(state.load()!=State::off) return ESP_ERR_INVALID_STATE;
            Bus bus(ticks(wait_ms));
            if(bus.error!=ESP_OK) return bus.error;
            err=mount_card();
            if(err!=ESP_OK) return err;
            // Catch removal during the mount before handing ownership out.
            err=probe(inserted);
            if(err!=ESP_OK || !inserted){
                auto cleanup=unmount_card();
                return cleanup!=ESP_OK ? cleanup : err!=ESP_OK ? err : ESP_ERR_NOT_FOUND;
            }
        } else if(state.load()!=State::mounted) return ESP_ERR_INVALID_STATE;
        std::strcpy(consumers[slot],name);
        return ESP_OK;
    }
    esp_err_t release(const char *name){
        if(!valid(name)) return ESP_ERR_INVALID_ARG;
        Guard guard(ticks(wait_ms));
        if(!guard.held) return ESP_ERR_TIMEOUT;
        int slot=find(name);
        if(slot<0 || depth){ ESP_LOGE(tag,"Unmatched release or active session: %s",name); return ESP_ERR_INVALID_STATE; }
        if(count()==1){
            Bus bus(ticks(wait_ms));
            if(bus.error!=ESP_OK) return bus.error; // Ownership unchanged.
            consumers[slot][0]=0;
            return unmount_card(); // Request consumed even on cleanup failure.
        }
        consumers[slot][0]=0;
        return ESP_OK;
    }
    bool has_request(const char *name){ if(!valid(name)) return false; Guard guard; return guard.held && find(name)>=0; }
    size_t get_consumer_count(){ Guard guard; return guard.held ? count() : 0; }
    State get_state(){ return state.load(); }
    bool is_available(){ Guard guard; return guard.held && check_mounted()==ESP_OK; }
    esp_err_t is_inserted(bool &inserted){ Guard guard; return guard.held ? probe(inserted) : ESP_ERR_NO_MEM; }
    esp_err_t get_card_info(CardInfo &info){
        Guard guard;
        if(!guard.held) return ESP_ERR_NO_MEM;
        auto err=check_mounted();
        if(err!=ESP_OK) return err;
        info = {static_cast<uint64_t>(card->csd.capacity) * static_cast<uint64_t>(card->csd.sector_size), static_cast<uint32_t>(card->csd.sector_size), static_cast<uint32_t>(card->cid.serial)};
        return ESP_OK;
    }
    esp_err_t request_raw(const char *name,CardInfo &info){
        if(!valid(name)) return ESP_ERR_INVALID_ARG;
        Guard guard(ticks(wait_ms));
        if(!guard.held) return ESP_ERR_TIMEOUT;
        if(terminal_fault || state.load()!=State::off || depth || count() || raw_owner[0]) return ESP_ERR_INVALID_STATE;
        bool inserted=false;
        auto err=probe(inserted);
        if(err!=ESP_OK) return err;
        if(!inserted) return ESP_ERR_NOT_FOUND;

        Bus bus(ticks(wait_ms));
        if(bus.error!=ESP_OK) return bus.error;
        err=open_raw_card();
        if(err!=ESP_OK) return err;
        std::strcpy(raw_owner,name);
        info={static_cast<uint64_t>(raw_card.csd.capacity)*raw_sector_size,raw_sector_size,static_cast<uint32_t>(raw_card.cid.serial)};
        return ESP_OK;
    }
    esp_err_t release_raw(const char *name){
        if(!valid(name)) return ESP_ERR_INVALID_ARG;
        Guard guard(ticks(wait_ms));
        if(!guard.held) return ESP_ERR_TIMEOUT;
        if(!owns_raw(name) || terminal_fault) return ESP_ERR_INVALID_STATE;
        Bus bus(ticks(wait_ms));
        if(bus.error!=ESP_OK) return bus.error;
        // A failed write may have left programming in progress. Do not cut
        // power to a present card until it responds to a status command.
        if(raw_write_uncertain){
            bool inserted=false;
            auto err=probe(inserted);
            if(err==ESP_OK && inserted) err=sdmmc_get_status(&raw_card);
            if(err!=ESP_OK){
                ESP_LOGW(tag,"Raw SD not ready for release: %s",esp_err_to_name(err));
                return err; // Keep owner and power; caller may retry release.
            }
        }
        raw_owner[0]=0;
        return close_raw_card();
    }
    esp_err_t read_sectors(const char *name,uint32_t sector,uint32_t sectors,void *buffer){
        return raw_transfer(name,sector,sectors,static_cast<uint8_t *>(buffer),nullptr);
    }
    esp_err_t write_sectors(const char *name,uint32_t sector,uint32_t sectors,const void *buffer){
        return raw_transfer(name,sector,sectors,nullptr,static_cast<const uint8_t *>(buffer));
    }

    Session::Session(const char *name,uint32_t timeout_ms){
        if(!valid(name)){ error_=ESP_ERR_INVALID_ARG; return; }
        auto handle=get_mutex();
        const auto start=xTaskGetTickCount();
        const auto budget=ticks(timeout_ms);
        if(!handle || xSemaphoreTakeRecursive(handle,budget)!=pdTRUE){ error_=ESP_ERR_TIMEOUT; return; }
        const int slot=find(name);
        if(slot<0 || (depth && session_consumer!=slot)){
            ESP_LOGE(tag,"Session without request or cross-consumer nesting: %s",name);
            error_=ESP_ERR_INVALID_STATE;
        } else {
            error_=check_mounted();
            if(error_==ESP_OK && !depth){
                const TickType_t elapsed=xTaskGetTickCount()-start;
                error_=acquire_bus(elapsed>=budget ? 0 : budget-elapsed);
                if(error_==ESP_OK) session_consumer=slot;
            }
        }
        if(error_!=ESP_OK){ xSemaphoreGiveRecursive(handle); return; }
        ++depth;
        task_=xTaskGetCurrentTaskHandle();
        locked_=true;
    }
    Session::~Session(){ close(); }
    void Session::close(){
        if(!locked_) return;
        if(task_!=xTaskGetCurrentTaskHandle() || !depth){ ESP_LOGE(tag,"Session closed by wrong task"); std::abort(); }
        if(--depth==0){ session_consumer=-1; release_bus(); }
        locked_=false;
        task_=nullptr;
        error_=ESP_ERR_INVALID_STATE;
        xSemaphoreGiveRecursive(get_mutex());
    }
}
