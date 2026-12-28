#include "UsbMsc.h"
#include "SD.h"
#include "System.h"
#include "Scheduler.h"
#include "sdkconfig.h"
#include "esp_blockdev.h"
#include "esp_private/usb_phy.h"
#include "hal/usb_serial_jtag_hal.h"
#include "hal/usb_serial_jtag_ll.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"
#include "device/usbd_pvt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic>

#if !CONFIG_TINYUSB_MSC_ENABLED || !CONFIG_TINYUSB_MSC_ASYNC_IO || CONFIG_TINYUSB_CDC_ENABLED || !CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#error "USB storage requires MSC async I/O and native Serial/JTAG console; disable TinyUSB CDC."
#endif
static_assert(CONFIG_TINYUSB_MSC_BUFSIZE == 4096);

namespace services::usb_storage_service::transport {
    namespace {
        namespace sd = hardware::sd;
        constexpr const char *consumer = "usb_storage";
        constexpr uint32_t sector_size = 512;
        constexpr unsigned disconnect_ms = 250; // Host-visible detach interval, not an I/O drain.
        esp_blockdev_t blockdev{};
        tinyusb_msc_storage_handle_t storage = nullptr;
        usb_phy_handle_t otg_phy = nullptr;
        bool raw_owned = false, msc_installed = false, usb_installed = false;
        bool serial_mode = true, fatal = false;
        std::atomic<bool> attached{false}, attached_once{false}, disconnecting{false};
        std::atomic<esp_err_t> first_io_error{ESP_OK}, delete_error{ESP_OK};
        TaskHandle_t stop_waiter = nullptr; // Set before deferred call, read by USB task.

        Result result(esp_err_t error = ESP_OK){ return {error, serial_mode, raw_owned, !fatal}; }

        esp_err_t remember_io_error(esp_err_t error){
            if(error != ESP_OK){
                esp_err_t expected = ESP_OK;
                if(first_io_error.compare_exchange_strong(expected, error)) scheduler::wake();
            }
            return error;
        }

        bool sector_range(uint64_t address, size_t length, uint32_t &first, uint32_t &count){
            const auto capacity = blockdev.geometry.disk_size;
            if(!length || address % sector_size || length % sector_size || address >= capacity || length > capacity - address) return false;
            first = static_cast<uint32_t>(address / sector_size);
            count = static_cast<uint32_t>(length / sector_size);
            return true;
        }

        esp_err_t read_blocks(esp_blockdev_handle_t handle, uint8_t *dest, size_t dest_size, uint64_t address, size_t length){
            uint32_t first = 0, count = 0;
            if(handle != &blockdev || !dest || dest_size < length || !sector_range(address, length, first, count)) return remember_io_error(ESP_ERR_INVALID_ARG);
            if(first_io_error.load() != ESP_OK) return ESP_ERR_INVALID_STATE;
            return remember_io_error(sd::read_sectors(consumer, first, count, dest));
        }

        esp_err_t write_blocks(esp_blockdev_handle_t handle, const uint8_t *src, uint64_t address, size_t length){
            uint32_t first = 0, count = 0;
            if(handle != &blockdev || !src || !sector_range(address, length, first, count)) return remember_io_error(ESP_ERR_INVALID_ARG);
            if(first_io_error.load() != ESP_OK) return ESP_ERR_INVALID_STATE;
            return remember_io_error(sd::write_sectors(consumer, first, count, src));
        }

        const esp_blockdev_ops_t ops = {
            .read = read_blocks,
            .write = write_blocks,
            .erase = nullptr,
            .sync = nullptr,
            .ioctl = nullptr,
            .release = nullptr
        };

        void event_cb(tinyusb_event_t *event, void *){
            if(event->id != TINYUSB_EVENT_ATTACHED && event->id != TINYUSB_EVENT_DETACHED) return;
            const bool connected = event->id == TINYUSB_EVENT_ATTACHED;
            if(connected && disconnecting.load(std::memory_order_acquire)) return;
            if(connected) attached_once.store(true, std::memory_order_release);
            attached.store(connected, std::memory_order_release);
            hardware::system::report_usb_storage_host(connected);
            scheduler::wake();
        }

        // Execute on the TinyUSB task, never concurrently with SCSI control
        // callbacks that briefly borrow the storage pointer. The pinned MSC
        // library unmaps the LUN and drains its async worker before freeing it.
        void delete_on_usb_task(void *){
            const auto error = tinyusb_msc_delete_storage(storage);
            if(error == ESP_OK) storage = nullptr;
            delete_error.store(error, std::memory_order_release);
            xTaskNotifyGive(stop_waiter);
            // USB is disconnected and the LUN is gone. Park this task at a
            // safe point until the CPU1 transition worker uninstalls the stack.
            if(error == ESP_OK) vTaskSuspend(nullptr);
        }

        esp_err_t restore_serial(){
            if(serial_mode) return ESP_OK;
            if(otg_phy){
                const auto error = usb_del_phy(otg_phy);
                if(error != ESP_OK) return error;
                otg_phy = nullptr;
            }
            // Same S3 HAL route used by usb_new_phy(SERIAL_JTAG), but do not
            // allocate a permanent PHY object: that would retain an OTG clock
            // and BBPLL consumer during normal battery/light-sleep operation.
            usb_serial_jtag_hal_phy_set_external(nullptr, false);
            usb_serial_jtag_ll_phy_disable_pull_override();
            serial_mode = true;
            return ESP_OK;
        }
    }

    bool enumerated(){ return attached.load(std::memory_order_acquire); }
    bool ever_enumerated(){ return attached_once.load(std::memory_order_acquire); }
    esp_err_t io_error(){ return first_io_error.load(std::memory_order_acquire); }

    Result start(uint32_t expected_serial){
        if(fatal || raw_owned || msc_installed || usb_installed || storage || otg_phy || !serial_mode) return result(ESP_ERR_INVALID_STATE);
        first_io_error.store(ESP_OK);
        attached.store(false);
        attached_once.store(false);
        disconnecting.store(false);

        sd::CardInfo info{};
        auto error = sd::request_raw(consumer, info);
        if(error != ESP_OK){
            if(sd::get_state() == sd::State::fault) fatal = true;
            return result(error);
        }
        raw_owned = true;
        // Never expose a replacement card while the original RAM dataset is parked.
        if(info.serial != expected_serial) return result(ESP_ERR_INVALID_STATE);
        if(info.sector_size != sector_size || !info.capacity_bytes || info.capacity_bytes % sector_size || info.capacity_bytes / sector_size > UINT32_MAX) return result(ESP_ERR_INVALID_SIZE);

        blockdev = {};
        blockdev.geometry.disk_size = info.capacity_bytes;
        blockdev.geometry.read_size = blockdev.geometry.write_size = blockdev.geometry.erase_size = sector_size;
        blockdev.ops = &ops; // Zero flags: writable, no erase-before-write.

        tinyusb_msc_driver_config_t msc{};
        msc.user_flags.auto_mount_off = 1;
        msc.async_io_task.size = 6144;
        msc.async_io_task.priority = TINYUSB_MSC_ASYNC_IO_TASK_DEFAULT_PRIO;
        msc.async_io_task.xCoreID = TINYUSB_MSC_ASYNC_IO_TASK_DEFAULT_AFFINITY;
        error = tinyusb_msc_install_driver(&msc);
        if(error != ESP_OK){
            if(error == ESP_ERR_INVALID_STATE) fatal = true;
            return result(error);
        }
        msc_installed = true;

        tinyusb_msc_storage_config_t cfg{};
        cfg.medium.blockdev = &blockdev;
        cfg.mount_point = TINYUSB_MSC_STORAGE_MOUNT_USB;
        cfg.fat_fs.do_not_format = true;
        cfg.fat_fs.config.format_if_mount_failed = false;
        error = tinyusb_msc_new_storage_blockdev(&cfg, &storage);
        if(error != ESP_OK) return result(error);
        tinyusb_msc_mount_point_t owner = TINYUSB_MSC_STORAGE_MOUNT_APP;
        error = tinyusb_msc_get_storage_mount_point(storage, &owner);
        if(error != ESP_OK || owner != TINYUSB_MSC_STORAGE_MOUNT_USB) return result(error != ESP_OK ? error : ESP_ERR_INVALID_STATE);

        // Separate PHY ownership from TinyUSB so restoration is explicit,
        // including failures before the USB device stack starts.
        serial_mode = false;
        usb_serial_jtag_ll_phy_enable_pad(false);
        vTaskDelay(pdMS_TO_TICKS(disconnect_ms));
        usb_phy_config_t phy{};
        phy.controller = USB_PHY_CTRL_OTG;
        phy.target = USB_PHY_TARGET_INT;
        phy.otg_mode = USB_OTG_MODE_DEVICE;
        phy.otg_speed = USB_PHY_SPEED_FULL;
        error = usb_new_phy(&phy, &otg_phy);
        if(error != ESP_OK){
            if(error == ESP_ERR_INVALID_STATE) fatal = true; // Unexpected PHY owner; don't steal it.
            return result(error);
        }

        tinyusb_config_t usb = TINYUSB_DEFAULT_CONFIG(event_cb);
        usb.phy.skip_setup = true;
        // System holds the no-light-sleep guard through suspend/teardown.
        usb.pm_lock_enable = false;
        error = tinyusb_driver_install(&usb);
        if(error != ESP_OK){
            // A timed-out startup may still have a task referring to library
            // state. Do not free its storage or attempt another PHY switch.
            if(error == ESP_ERR_TIMEOUT || error == ESP_ERR_INVALID_STATE || tud_inited()) fatal = true;
            return result(error);
        }
        usb_installed = true;
        // The event handler is installed by the library after starting the
        // USB task. Reconcile a host that enumerated before handler registration.
        if(tud_mounted()){
            attached_once.store(true);
            attached.store(true);
            hardware::system::report_usb_storage_host(true);
        }
        return result();
    }

    Result stop(){
        if(fatal) return result(ESP_ERR_INVALID_STATE);
        if(usb_installed){
            disconnecting.store(true, std::memory_order_release);
            if(!tud_disconnect()){ fatal = true; return result(ESP_FAIL); }
            attached.store(false, std::memory_order_release);
            hardware::system::report_usb_storage_host(false);
            // No new host transactions after detach. The interval does NOT
            // establish drain completion: the MSC deletion below must succeed.
            vTaskDelay(pdMS_TO_TICKS(disconnect_ms));
            stop_waiter = xTaskGetCurrentTaskHandle();
            usbd_defer_func(delete_on_usb_task, nullptr, false);
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            auto error = delete_error.load(std::memory_order_acquire);
            stop_waiter = nullptr;
            if(error != ESP_OK){ fatal = true; return result(error); }
            error = tinyusb_driver_uninstall();
            if(error != ESP_OK){ fatal = true; return result(error); }
            usb_installed = false;
        }
        // Startup can fail before the TinyUSB task exists. Then no callback
        // can reference the LUN and destruction on the transition task is safe.
        if(storage){
            const auto error = tinyusb_msc_delete_storage(storage);
            if(error != ESP_OK){ fatal = true; return result(error); }
            storage = nullptr;
        }
        if(msc_installed){
            const auto error = tinyusb_msc_uninstall_driver();
            if(error != ESP_OK){ fatal = true; return result(error); }
            msc_installed = false;
        }
        attached.store(false);
        hardware::system::report_usb_storage_host(false);

        auto error = restore_serial();
        if(error != ESP_OK) return result(error);
        if(raw_owned){
            error = sd::release_raw(consumer);
            const auto state = sd::get_state();
            // The raw driver consumes ownership once terminal cleanup starts.
            raw_owned = state == sd::State::raw;
            if(state == sd::State::fault) fatal = true;
            if(error != ESP_OK) return result(error);
            if(raw_owned || state != sd::State::off){ fatal = true; return result(ESP_ERR_INVALID_STATE); }
        }
        return result();
    }
}
