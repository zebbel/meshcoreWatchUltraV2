#include "BHI260AP.h"
#include "AXP2101.h"
#include "Board.h"
#include "EventBus.h"
#include "Scheduler.h"

#include "bhy2.h"
#include "bhy2_parse.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <cstring>
#include <cstdint>

extern const uint8_t firmware_start[] asm("_binary_BHI260AP_klio_fw_start");
extern const uint8_t firmware_end[] asm("_binary_BHI260AP_klio_fw_end");

namespace hardware::bhi260ap {
    namespace {
        constexpr const char *tag = "BHI260AP";
        constexpr auto pin = board::pins::motion_irq;
        constexpr uint8_t address = 0x28;
        constexpr uint32_t bus_hz = 400000;
        constexpr uint32_t wire_size = 64;
        constexpr uint32_t firmware_size = 123696;
        constexpr uint32_t fifo_size = 2048;
        constexpr unsigned upload_packets_per_pass = 8;
        constexpr int64_t power_settle_us = 20000, boot_settle_us = 30000;
        constexpr int64_t sample_timeout_us = 1000000, sample_interval_us = 50000;
        constexpr int64_t refresh_timeout_us = 2000000, retry_fifo_us = 20000;
        constexpr FeatureMask raw_mask = bit(Feature::accelerometer) | bit(Feature::gyroscope);
        // Keep both FIFO interrupts enabled: masking non-wake FIFO prevented
        // reliable wrist wake in the user's target test. Status/debug stay masked.
        constexpr uint8_t interrupt_control =
            BHY2_ICTL_DISABLE_STATUS_FIFO | BHY2_ICTL_DISABLE_DEBUG;
        // HIRQ active high, level, push-pull; both FIFO channels and faults unmasked.
        struct Definition { Feature feature; uint8_t id; uint8_t frame_size; float rate; const char *name; };
        constexpr Definition definitions[] = {
            {Feature::wrist, BHY2_SENSOR_ID_WRIST_TILT_GESTURE, 1, 1.0f, "Wrist tilt gesture"},
            {Feature::step_counter, BHY2_SENSOR_ID_STC, 5, 1.0f, "Step counter"},
            {Feature::activity, BHY2_SENSOR_ID_AR, 3, 1.0f, "Activity recognition"},
            {Feature::stationary, BHY2_SENSOR_ID_STATIONARY_DET, 1, 1.0f, "Stationary detection"},
            {Feature::significant_motion, BHY2_SENSOR_ID_SIG, 1, 1.0f, "Significant motion"},
            {Feature::orientation, BHY2_SENSOR_ID_DEVICE_ORI, 2, 1.0f, "Device orientation"},
            {Feature::accelerometer, BHY2_SENSOR_ID_ACC, 7, 25.0f, "Accelerometer"},
            {Feature::gyroscope, BHY2_SENSOR_ID_GYRO, 7, 25.0f, "Gyroscope"},
        };
        static_assert(sizeof(definitions) / sizeof(*definitions) == 8);
        constexpr uint8_t pending_fifo_mask = BHY2_IST_MASK_FIFO | BHY2_IST_MASK_DEBUG;
        struct Mailbox {
            FeatureMask desired = default_features;
            uint32_t raw_token[2]{};
            uint32_t refresh = 0;
            bool retry = false;
        };
        portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
        Status cached{}; Mailbox mailbox{};
        // Main only below, except irq_pending under lock and the ISR.
        Status live{};
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
        // Only irq_callbacks is ISR-written (existing lock). All other fields
        // and the per-drain flags are Main-only. No additional FIFO reads.
        FifoDiagnostics fifo_diagnostics{};
        uint8_t drain_channels = 0;
#endif
        bool dirty = false, irq_pending = false, handler_installed = false, wake_armed = false;
        bool wrist_hint = false, sensor_fault = false, significant_rearm = false;
        unsigned stuck_passes = 0;
        uint32_t frames = 0, upload_offset = 0;
        int64_t phase_due = 0, next_fifo = 0, refresh_deadline = 0;
        uint32_t refresh_in_progress = 0;
        bool refresh_active = false;
        uint32_t sample_token[2]{};
        int64_t sample_deadline[2]{};
        enum class Phase : uint8_t { power_settle, upload, discover };
        Phase phase = Phase::power_settle;
        i2c_master_dev_handle_t device = nullptr;
        bhy2_dev *dev = nullptr;
        uint8_t *fifo = nullptr;
        esp_err_t io_error = ESP_OK;
        const char *failure_stage = "initialization";

        unsigned raw_index(Feature f){ return f == Feature::gyroscope ? 1U : 0U; }
        VectorSample &sample(Feature f){ return f == Feature::gyroscope ? live.gyroscope : live.accelerometer; }
        bool is_raw(Feature f){ return (bit(f) & raw_mask) != 0; }
        const Definition *definition(uint8_t id){
            for(const auto &d : definitions) if(d.id == id) return &d;
            return nullptr;
        }
        Mailbox read_mailbox(){
            portENTER_CRITICAL(&lock);
            auto m = mailbox;
            mailbox.retry = false;
            portEXIT_CRITICAL(&lock);
            return m;
        }
        void publish_status(){
            if(!dirty && !wrist_hint) return;
            dirty = false;
            portENTER_CRITICAL(&lock);
            live.requested = mailbox.desired;
            ++live.revision;
            cached = live;
            portEXIT_CRITICAL(&lock);
            uint32_t dropped = 0;
            if(wrist_hint && !events::publish(events::WristTilt{})) ++dropped;
            wrist_hint = false;
            if(!events::publish(events::MotionStatusChanged{live.revision})) ++dropped;
            if(dropped){
                live.dropped_events += dropped;
                portENTER_CRITICAL(&lock);
                cached.dropped_events = live.dropped_events;
                portEXIT_CRITICAL(&lock);
            }
        }
        bool take_irq(){
            portENTER_CRITICAL(&lock);
            const bool pending = irq_pending; irq_pending = false;
            portEXIT_CRITICAL(&lock);
            return pending;
        }
        void irq_handler(void *){
            gpio_intr_disable(pin);
            portENTER_CRITICAL_ISR(&lock);
            irq_pending = true;
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
            ++fifo_diagnostics.irq_callbacks;
#endif
            portEXIT_CRITICAL_ISR(&lock);
            scheduler::wake_from_isr();
        }
        esp_err_t mask_irq(){
            esp_err_t err = gpio_intr_disable(pin);
            if(wake_armed){
                const auto e = gpio_wakeup_disable(pin);
                if(e == ESP_OK) wake_armed = false;
                if(err == ESP_OK) err = e;
            }
            return err;
        }
        esp_err_t arm_irq(){
            auto err = gpio_sleep_sel_dis(pin);
            if(err == ESP_OK) err = gpio_set_intr_type(pin, GPIO_INTR_HIGH_LEVEL);
            if(err == ESP_OK){
                err = gpio_wakeup_enable(pin, GPIO_INTR_HIGH_LEVEL);
                if(err == ESP_OK) wake_armed = true;
            }
            if(err == ESP_OK) err = esp_sleep_enable_gpio_wakeup();
            if(err == ESP_OK) err = gpio_intr_enable(pin);
            return err;
        }
        esp_err_t setup_gpio(){
            if(handler_installed) return ESP_OK;
            gpio_config_t c{};
            c.pin_bit_mask = 1ULL << pin; c.mode = GPIO_MODE_INPUT;
            c.pull_down_en = GPIO_PULLDOWN_ENABLE; c.intr_type = GPIO_INTR_DISABLE;
            auto err = gpio_config(&c);
            if(err == ESP_OK) err = gpio_isr_handler_add(pin, irq_handler, nullptr);
            if(err == ESP_OK){ handler_installed = true; err = gpio_intr_disable(pin); }
            return err;
        }
        // Synchronous I2C; stage all wire bytes in the internal Main stack.
        // Vendor context and FIFO may therefore be kept entirely in PSRAM.
        int8_t transport_result(esp_err_t err){
            if(err != ESP_OK && io_error == ESP_OK) io_error = err;
            return err == ESP_OK ? BHY2_INTF_RET_SUCCESS : -1;
        }
        int8_t bus_read(uint8_t reg, uint8_t *out, uint32_t n, void *){
            if(!device || !out || !n || n > wire_size) return transport_result(ESP_ERR_INVALID_SIZE);
            uint8_t tmp[wire_size];
            const auto err = i2c_master_transmit_receive(device, &reg, 1, tmp, n, 50);
            if(err == ESP_OK) std::memcpy(out, tmp, n);
            return transport_result(err);
        }
        int8_t bus_write(uint8_t reg, const uint8_t *data, uint32_t n, void *){
            if(!device || !data || !n || n > wire_size) return transport_result(ESP_ERR_INVALID_SIZE);
            uint8_t tmp[wire_size + 1]; tmp[0] = reg;
            std::memcpy(tmp + 1, data, n);
            return transport_result(i2c_master_transmit(device, tmp, n + 1, 50));
        }
        void delay_us(uint32_t us, void *){
            if(us < 1000){ esp_rom_delay_us(us); return; }
            // Round up and add a tick so the hardware wait cannot end early.
            const uint64_t ticks = (uint64_t(us) * configTICK_RATE_HZ + 999999) / 1000000;
            vTaskDelay(static_cast<TickType_t>(ticks + 1));
        }
        template<class Call> bool api(const char *stage, Call call){
            io_error = ESP_OK;
            const auto rc = call();
            if(rc == BHY2_OK && io_error == ESP_OK) return true;
            live.bosch_error = rc; live.transport_error = io_error;
            live.last_error = io_error != ESP_OK ? io_error : rc == BHY2_E_TIMEOUT ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_RESPONSE;
            failure_stage = stage;
            return false;
        }
        bool error(const char *stage, esp_err_t err){
            failure_stage = stage; live.last_error = err; return false;
        }
        void invalidate_observations(){
            live.steps_valid = false;
            live.activity_known = live.activity_active = 0;
            live.orientation_valid = false;
        }
        void cancel_raw(SampleState result, bool clear_desired){
            for(const auto &d : definitions){
                if(!is_raw(d.feature)) continue;
                auto &s = sample(d.feature);
                if(s.state == SampleState::pending) s.state = result;
                if(clear_desired){
                    const unsigned i = raw_index(d.feature);
                    portENTER_CRITICAL(&lock);
                    // Do not consume a newer request accepted during this pass.
                    if(mailbox.raw_token[i] == sample_token[i]) mailbox.desired &= ~bit(d.feature);
                    portEXIT_CRITICAL(&lock);
                }
            }
        }
        esp_err_t power_down(){
            auto err = handler_installed ? mask_irq() : ESP_OK;
            take_irq();
            if(device){
                const auto e = i2c_master_bus_rm_device(device);
                if(e == ESP_OK) device = nullptr;
                if(err == ESP_OK) err = e;
            }
            // ALDO4 belongs to this sensor foundation; never alter other rails.
            const auto e = axp2101::set_power(axp2101::Rail::sensor, false);
            live.rail_known = e == ESP_OK;
            if(e == ESP_OK) live.rail_on = false;
            if(err == ESP_OK) err = e;
            heap_caps_free(fifo); fifo = nullptr;
            heap_caps_free(dev); dev = nullptr;
            live.active = 0;
            significant_rearm = false; sensor_fault = false; wrist_hint = false;
            invalidate_observations();
            if(refresh_active){
                live.refresh_completed = refresh_in_progress;
                live.refresh_error = ESP_ERR_INVALID_STATE;
                live.refreshed_at_us = scheduler::now_us();
                refresh_active = false;
            }
            dirty = true;
            return err;
        }
        void fault(){
            const auto cause = live.last_error;
            portENTER_CRITICAL(&lock);
            for(const auto &d : definitions){
                if(is_raw(d.feature) && ((mailbox.desired & bit(d.feature)) || sample(d.feature).state == SampleState::pending)){
                    sample(d.feature).state = SampleState::failed;
                    mailbox.desired &= ~bit(d.feature);
                }
            }
            portEXIT_CRITICAL(&lock);
            const auto cleanup = power_down();
            live.state = State::fault;
            ESP_LOGE(tag, "%s failed: %s (Bosch=%d, I2C=%s); cleanup=%s; explicit retry required",
                failure_stage, esp_err_to_name(cause), static_cast<int>(live.bosch_error),
                esp_err_to_name(live.transport_error), esp_err_to_name(cleanup));
            dirty = true;
        }
        bool start(const Mailbox &m){
            live.last_error = live.transport_error = ESP_OK; live.bosch_error = 0;
            live.product_id = live.chip_id = 0; live.kernel_version = 0;
            live.capabilities_known = false; live.supported = live.active = 0;
            sample_token[0] = m.raw_token[0]; sample_token[1] = m.raw_token[1];
            for(const auto &d : definitions) if(is_raw(d.feature) && (m.desired & bit(d.feature))) sample(d.feature).state = SampleState::pending;
            auto err = setup_gpio();
            if(err != ESP_OK) return error("GPIO8 setup", err);
            const uintptr_t start_addr = reinterpret_cast<uintptr_t>(firmware_start);
            const uintptr_t end_addr = reinterpret_cast<uintptr_t>(firmware_end);
            if(end_addr < start_addr || end_addr - start_addr != firmware_size || firmware_start[0] != 0x2b || firmware_start[1] != 0x66)
                return error("embedded firmware length/magic", ESP_ERR_INVALID_RESPONSE);
            dev = static_cast<bhy2_dev *>(heap_caps_calloc(1, sizeof(bhy2_dev), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            fifo = static_cast<uint8_t *>(heap_caps_malloc(fifo_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if(!dev || !fifo) return error("PSRAM allocation", ESP_ERR_NO_MEM);
            i2c_device_config_t c{}; c.dev_addr_length = I2C_ADDR_BIT_LEN_7;
            c.device_address = address; c.scl_speed_hz = bus_hz;
            if(device) return error("I2C device cleanup", ESP_ERR_INVALID_STATE);
            err = i2c_master_bus_add_device(board::i2c_bus(), &c, &device);
            if(err != ESP_OK) return error("I2C add device", err);
            err = axp2101::set_power(axp2101::Rail::sensor, true);
            live.rail_known = err == ESP_OK;
            if(err != ESP_OK) return error("ALDO4 enable", err);
            live.rail_on = true;
            live.state = State::starting;
            phase = Phase::power_settle; phase_due = scheduler::now_us() + power_settle_us;
            upload_offset = 0; stuck_passes = 0; next_fifo = 0; ++live.generation;
            dirty = true;
            ESP_LOGI(tag, "Starting: I2C=0x%02X %lu Hz, Klio RAM firmware=%lu bytes, PSRAM context=%u FIFO=%lu",
                address, static_cast<unsigned long>(bus_hz), static_cast<unsigned long>(firmware_size),
                static_cast<unsigned>(sizeof(bhy2_dev)), static_cast<unsigned long>(fifo_size));
            return true;
        }
        uint16_t le16(const uint8_t *p){ return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
        uint32_t le32(const uint8_t *p){ return uint32_t(le16(p)) | (uint32_t(le16(p + 2)) << 16); }
        void fifo_callback(const bhy2_fifo_parse_data_info *info, void *){
            if(!info) return;
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
            switch(info->fifo_type){
                case BHY2_FIFO_TYPE_WAKEUP:
                    ++fifo_diagnostics.wake_callbacks; drain_channels |= 1U; break;
                case BHY2_FIFO_TYPE_NON_WAKEUP:
                    ++fifo_diagnostics.nonwake_callbacks; drain_channels |= 2U; break;
                case BHY2_FIFO_TYPE_STATUS:
                    ++fifo_diagnostics.status_callbacks; break;
                default: ++fifo_diagnostics.other_callbacks; break;
            }
#endif
            const auto id = info->sensor_id;
            const auto *p = info->data_ptr;
            if(id == BHY2_SYS_ID_META_EVENT || id == BHY2_SYS_ID_META_EVENT_WU){
                if(info->data_size != 4 || !p){ ++live.malformed_reports; dirty = true; return; }
                ++frames;
                if(p[0] == BHY2_META_EVENT_FIFO_OVERFLOW){
                    ++live.fifo_overflows;
                    // New cumulative step/orientation records can recover validity.
                    // Activity reports are deltas: all bits become unknown until observed.
                    invalidate_observations(); dirty = true;
                }else if(p[0] == BHY2_META_EVENT_SENSOR_ERROR || p[0] == BHY2_META_EVENT_RESET ||
                         (p[0] == BHY2_META_EVENT_INITIALIZED && live.state == State::ready)){
                    sensor_fault = true;
                }
                return;
            }
            const auto *d = definition(id);
            if(!d) return;
            if(info->data_size != d->frame_size || (d->frame_size > 1 && !p)){
                ++live.malformed_reports; dirty = true; return;
            }
            ++frames;
            if(!(live.active & bit(d->feature))) return;
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
            if(d->feature == Feature::wrist) ++fifo_diagnostics.wrist_reports;
            if(d->feature == Feature::step_counter) ++fifo_diagnostics.step_reports;
#endif
            const auto now = scheduler::now_us();
            switch(d->feature){
                case Feature::wrist:
                    ++live.wrist_sequence; live.wrist_at_us = now; wrist_hint = true; break;
                case Feature::step_counter: {
                    const auto value = le32(p);
                    if(live.steps_valid && value < live.steps) ++live.step_epoch;
                    live.steps = value; live.steps_valid = true; live.steps_observed_at_us = now; break;
                }
                case Feature::activity: {
                    const uint16_t flags = le16(p);
                    const uint8_t ended = uint8_t(flags & 0x7f), started = uint8_t((flags >> 8) & 0x7f);
                    const uint8_t ambiguous = started & ended;
                    live.activity_known = (live.activity_known | ended | started) & ~ambiguous;
                    live.activity_active = ((live.activity_active & ~ended) | started) & live.activity_known;
                    live.activity_last_flags = flags; live.activity_observed_at_us = now; break;
                }
                case Feature::stationary:
                    ++live.stationary_sequence; live.stationary_at_us = now; break;
                case Feature::significant_motion:
                    ++live.significant_sequence; live.significant_at_us = now; significant_rearm = true; break;
                case Feature::orientation:
                    if(p[0] > 3){ ++live.malformed_reports; live.orientation_valid = false; break; }
                    live.orientation = static_cast<Orientation>(p[0]); live.orientation_valid = true;
                    live.orientation_observed_at_us = now; break;
                case Feature::accelerometer: case Feature::gyroscope: {
                    auto &s = sample(d->feature);
                    if(s.state != SampleState::pending) return; // accept only the first frame
                    bhy2_data_xyz xyz{}; bhy2_parse_xyz(p, &xyz);
                    s.x = xyz.x; s.y = xyz.y; s.z = xyz.z; s.observed_at_us = now;
                    s.state = SampleState::received; ++s.sequence; break;
                }
            }
            dirty = true;
        }
        bool interrupt_status(uint8_t &flags){
            if(!api("interrupt status", [&]{ return bhy2_get_interrupt_status(&flags, dev); })) return false;
            if(flags & BHY2_IST_MASK_RESET_FAULT) return error("sensor reset/fault interrupt", ESP_ERR_INVALID_RESPONSE);
            return true;
        }
        bool drain(uint8_t &remaining){
            // Mask only our GPIO wake while servicing a latched high interrupt.
            auto e = mask_irq();
            if(e != ESP_OK) return error("mask GPIO8", e);
            take_irq();
            const uint32_t previous = frames;
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
            ++fifo_diagnostics.drain_calls;
            drain_channels = 0;
#endif
            if(!api("FIFO processing", [&]{ return bhy2_get_and_process_fifo(fifo, fifo_size, dev); })){
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
                ++fifo_diagnostics.drain_failures;
#endif
                return false;
            }
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
            switch(drain_channels){
                case 1: ++fifo_diagnostics.wake_only_drains; break;
                case 2: ++fifo_diagnostics.nonwake_only_drains; break;
                case 3: ++fifo_diagnostics.mixed_drains; break;
                default: ++fifo_diagnostics.other_or_empty_drains; break;
            }
#endif
            if(sensor_fault) return error("sensor fault meta event", ESP_ERR_INVALID_RESPONSE);
            if(!interrupt_status(remaining)) return false;
            // A valid burst is never a stuck-line fault. Only repeated high/no
            // progress passes fail closed; this also handles a shorted IRQ.
            if(gpio_get_level(pin) && frames == previous){
                if(++stuck_passes >= 4) return error("GPIO8 stuck high without FIFO progress", ESP_ERR_TIMEOUT);
            }else stuck_passes = 0;
            return true;
        }
        bool discover(){
            if(!api("kernel version", [&]{ return bhy2_get_kernel_version(&live.kernel_version, dev); })) return false;
            if(!live.kernel_version) return error("kernel not running", ESP_ERR_INVALID_RESPONSE);
            for(const uint8_t id : {BHY2_SYS_ID_META_EVENT, BHY2_SYS_ID_META_EVENT_WU}){
                if(!api("register meta callback", [&]{ return bhy2_register_fifo_parse_callback(id, fifo_callback, nullptr, dev); })) return false;
            }
            // Bosch reference drains the initial meta events before discovery.
            // No virtual sensor is configured yet.
            uint8_t remaining = 0;
            if(!drain(remaining)) return false;
            if(!api("virtual sensor list", [&]{ return bhy2_update_virtual_sensor_list(dev); })) return false;
            for(const auto &d : definitions){
                if(!bhy2_is_sensor_available(d.id, dev) || dev->event_size[d.id] != d.frame_size){
                    ESP_LOGW(tag, "Virtual sensor %s (ID %u) unavailable or unexpected frame size %u; no substitution",
                        d.name, d.id, dev->event_size[d.id]);
                    continue;
                }
                if(!api("register sensor callback", [&]{ return bhy2_register_fifo_parse_callback(d.id, fifo_callback, nullptr, dev); })) return false;
                live.supported |= bit(d.feature);
            }
            // T-Watch Ultra: identity mapping corrected the reversed wrist
            // gesture in the user's wearing test. Other axis consumers still
            // require independent physical verification.
            const bhy2_orient_matrix remap{{1,0,0,0,1,0,0,0,1}};
            if(!api("accelerometer axis remap", [&]{ return bhy2_set_orientation_matrix(BHY2_PHYS_SENSOR_ID_ACCELEROMETER, remap, dev); }) ||
               !api("gyroscope axis remap", [&]{ return bhy2_set_orientation_matrix(BHY2_PHYS_SENSOR_ID_GYROSCOPE, remap, dev); })) return false;
            // Drain boot-time meta records before enabling any feature, so a
            // boot INITIALIZED record cannot be mistaken for an unexpected reset.
            if(!drain(remaining)) return false;
            return true;
        }
        bool boot_pass(){
            if(scheduler::now_us() < phase_due){ scheduler::request_deadline(phase_due); return true; }
            if(phase == Phase::power_settle){
                if(!api("Bosch init", [&]{ return bhy2_init(BHY2_I2C_INTERFACE, bus_read, bus_write, delay_us, wire_size, nullptr, dev); }) ||
                   !api("soft reset", [&]{ return bhy2_soft_reset(dev); }) ||
                   !api("product ID", [&]{ return bhy2_get_product_id(&live.product_id, dev); }) ||
                   !api("chip ID", [&]{ return bhy2_get_chip_id(&live.chip_id, dev); })) return false;
                if(live.product_id != BHY2_PRODUCT_ID || (live.chip_id != 0x70 && live.chip_id != 0xf0)){
                    ESP_LOGE(tag, "Unexpected product=0x%02X chip=0x%02X", live.product_id, live.chip_id);
                    return error("BHI260AP identity", ESP_ERR_INVALID_RESPONSE);
                }
                if(!api("interrupt configuration", [&]{ return bhy2_set_host_interrupt_ctrl(interrupt_control, dev); }) ||
                   !api("host interface configuration", [&]{ return bhy2_set_host_intf_ctrl(BHY2_HIF_CTRL_ASYNC_STATUS_CHANNEL, dev); })) return false;
                phase = Phase::upload;
            }
            if(phase == Phase::upload){
                for(unsigned i = 0; i < upload_packets_per_pass && upload_offset < firmware_size; ++i){
                    const auto n = std::min(wire_size, firmware_size - upload_offset);
                    if(!api("Klio firmware upload", [&]{ return bhy2_upload_firmware_to_ram_partly(firmware_start + upload_offset,
                            firmware_size, upload_offset, n, dev); })) return false;
                    upload_offset += n;
                }
                if(upload_offset < firmware_size){ scheduler::request_deadline(scheduler::now_us()); return true; }
                if(!api("boot Klio RAM", [&]{ return bhy2_boot_from_ram(dev); })) return false;
                phase = Phase::discover; phase_due = scheduler::now_us() + boot_settle_us;
                scheduler::request_deadline(phase_due); return true;
            }
            if(!live.capabilities_known){
                if(!discover()) return false;
                live.capabilities_known = true;
            }
            uint8_t remaining = 0;
            if(!drain(remaining)) return false;
            if(remaining & pending_fifo_mask || gpio_get_level(pin)){
                phase_due = scheduler::now_us() + retry_fifo_us;
                scheduler::request_deadline(phase_due); return true;
            }
            // Verify that the runtime IRQ mask is still the expected one after boot.
            uint8_t actual = 0;
            if(!api("read interrupt mask", [&]{ return bhy2_get_host_interrupt_ctrl(&actual, dev); })) return false;
            if(actual != interrupt_control){
                if(!api("restore interrupt mask", [&]{ return bhy2_set_host_interrupt_ctrl(interrupt_control, dev); }) ||
                   !api("verify interrupt mask", [&]{ return bhy2_get_host_interrupt_ctrl(&actual, dev); })) return false;
                if(actual != interrupt_control) return error("interrupt mask readback", ESP_ERR_INVALID_RESPONSE);
            }
            live.state = State::ready; dirty = true;
            ESP_LOGI(tag, "Ready: product=0x%02X chip=0x%02X kernel=%u supported=0x%02X; GPIO8 high-level wake, both FIFO IRQs enabled",
                live.product_id, live.chip_id, live.kernel_version, static_cast<unsigned>(live.supported));
            if(!(live.supported & bit(Feature::wrist))) ESP_LOGW(tag, "Approved wrist gesture ID 67 absent; wrist wake unavailable (no fallback)");
            return true;
        }
        bool configure(const Definition &d, bool enabled){
            if(!api(enabled ? "enable virtual sensor" : "disable virtual sensor", [&]{
                return bhy2_set_virt_sensor_cfg(d.id, enabled ? d.rate : 0.0f, 0, dev);
            })) return false;
            if(enabled) live.active |= bit(d.feature); else live.active &= ~bit(d.feature);
            dirty = true;
            if(d.feature == Feature::step_counter){ live.steps_valid = false; if(enabled) ++live.step_epoch; }
            if(d.feature == Feature::activity) live.activity_known = live.activity_active = 0;
            if(d.feature == Feature::orientation) live.orientation_valid = false;
            if(d.feature == Feature::significant_motion && !enabled) significant_rearm = false;
            if(d.feature != Feature::significant_motion || !enabled)
                ESP_LOGI(tag, "Virtual sensor %s %s", d.name, enabled ? "enabled" : "disabled");
            return true;
        }
        void complete_raw(Feature f, uint32_t token){
            portENTER_CRITICAL(&lock);
            if(mailbox.raw_token[raw_index(f)] == token) mailbox.desired &= ~bit(f);
            portEXIT_CRITICAL(&lock);
        }
        bool apply_config(Mailbox &m){
            // Unsupported persistent requests remain visible. Unsupported one-shot
            // requests terminate explicitly instead of causing a boot/retry loop.
            for(const auto &d : definitions){
                const auto b = bit(d.feature);
                if(is_raw(d.feature) && !(m.desired & b) && !(live.active & b) && sample(d.feature).state == SampleState::pending){
                    sample(d.feature).state = SampleState::cancelled; dirty = true;
                }
                if(is_raw(d.feature) && (m.desired & b) && !(live.supported & b)){
                    sample(d.feature).state = SampleState::unsupported;
                    complete_raw(d.feature, m.raw_token[raw_index(d.feature)]);
                    m.desired &= ~b; dirty = true;
                }
            }
            const auto target = m.desired & live.supported;
            // First stop features the application has disabled, or completed one-shots.
            for(const auto &d : definitions){
                const auto b = bit(d.feature);
                if(!(live.active & b)) continue;
                if(is_raw(d.feature)){
                    auto &s = sample(d.feature); const auto i = raw_index(d.feature);
                    const bool superseded = sample_token[i] != m.raw_token[i];
                    if(s.state == SampleState::pending && !superseded && (target & b) && scheduler::now_us() >= sample_deadline[i]){
                        s.state = SampleState::timeout; dirty = true;
                    }
                    if(!(target & b) || superseded || s.state != SampleState::pending){
                        if(s.state == SampleState::pending) s.state = SampleState::cancelled;
                        if(!configure(d, false)) return false;
                        if(!superseded){ complete_raw(d.feature, sample_token[i]); m.desired &= ~b; }
                    }
                }else if(!(target & b)){
                    if(!configure(d, false)) return false;
                }
            }
            if(significant_rearm && (live.active & bit(Feature::significant_motion))){
                // Bosch ID 55 is one-shot. Its next occurrence is explicitly rearmed.
                significant_rearm = false;
                const auto &d = definitions[static_cast<unsigned>(Feature::significant_motion)];
                if(!configure(d, true)) return false;
            }
            const auto add = (m.desired & live.supported) & ~live.active;
            if(!add) return true;
            // Drain old FIFO blocks before enabling new streams. Do not clear the
            // shared nonwake FIFO, as that would lose pending step observations.
            uint8_t flags = 0;
            if(!interrupt_status(flags)) return false;
            if(flags & pending_fifo_mask){
                if(!drain(flags)) return false;
                if(flags & pending_fifo_mask){ scheduler::request_deadline(scheduler::now_us()); return true; }
            }
            for(const auto &d : definitions){
                if(!(add & bit(d.feature))) continue;
                if(is_raw(d.feature)){
                    const auto i = raw_index(d.feature); auto &s = sample(d.feature);
                    sample_token[i] = m.raw_token[i]; s.state = SampleState::pending;
                    s.range = 0; s.observed_at_us = 0;
                    sample_deadline[i] = scheduler::now_us() + sample_timeout_us;
                    if(!configure(d, true)) return false;
                    bhy2_virt_sensor_conf config{};
                    if(!api("IMU full-scale range", [&]{ return bhy2_get_virt_sensor_cfg(d.id, &config, dev); })) return false;
                    s.range = config.range;
                    next_fifo = scheduler::now_us() + sample_interval_us;
                }else if(!configure(d, true)) return false;
            }
            return true;
        }
        void finish_refresh(esp_err_t result){
            live.refresh_completed = refresh_in_progress; live.refresh_error = result;
            live.refreshed_at_us = scheduler::now_us(); refresh_active = false; dirty = true;
        }
        bool ready_pass(Mailbox &m){
            if(!apply_config(m)) return false;
            if(!(m.desired & live.supported) && !live.active){
                if(m.refresh != live.refresh_completed){ refresh_in_progress = m.refresh; finish_refresh(ESP_ERR_INVALID_STATE); }
                auto e = power_down();
                if(e != ESP_OK) return error("ALDO4 disable", e);
                live.state = State::off; dirty = true; return true;
            }
            if(m.refresh != live.refresh_completed && (!refresh_active || refresh_in_progress != m.refresh)){
                refresh_in_progress = m.refresh; refresh_active = true;
                refresh_deadline = scheduler::now_us() + refresh_timeout_us;
            }
            const auto now = scheduler::now_us();
            const bool raw_pending = (live.active & raw_mask) != 0;
            const bool pending = take_irq();
            // A latched IRQ is serviced immediately; cooldown only limits a
            // continuously asserted line, not a new low-to-high event.
            if(pending) next_fifo = std::min(next_fifo, now);
            uint8_t flags = 0;
            if((pending || gpio_get_level(pin) || refresh_active || raw_pending) && now >= next_fifo){
                if(!drain(flags)) return false;
                // Stop completed raw streams and rearms one-shot motion.
                if(!apply_config(m)) return false;
                if(refresh_active && !(flags & pending_fifo_mask)) finish_refresh(ESP_OK);
                next_fifo = scheduler::now_us() + (gpio_get_level(pin) ? retry_fifo_us : (flags & pending_fifo_mask) && refresh_active ? 1000 : sample_interval_us);
            }
            if(refresh_active && scheduler::now_us() >= refresh_deadline) finish_refresh(ESP_ERR_TIMEOUT);
            if(gpio_get_level(pin)){
                // Do not arm a currently asserted wake level while waiting to drain.
                const auto e = mask_irq(); if(e != ESP_OK) return error("mask asserted GPIO8", e);
                scheduler::request_deadline(std::max(next_fifo, scheduler::now_us() + 1000));
            }else if(!wake_armed || pending){
                const auto e = arm_irq(); if(e != ESP_OK) return error("arm GPIO8", e);
            }
            if(refresh_active || (live.active & raw_mask)) scheduler::request_deadline(std::max(next_fifo, scheduler::now_us()));
            if(refresh_active) scheduler::request_deadline(refresh_deadline);
            for(const auto &d : definitions) if(is_raw(d.feature) && (live.active & bit(d.feature)))
                scheduler::request_deadline(sample_deadline[raw_index(d.feature)]);
            if((m.desired & live.supported) != live.active || !live.active) scheduler::request_deadline(scheduler::now_us());
            return true;
        }
    }

    esp_err_t init(){
        if(live.state != State::uninitialized) return ESP_ERR_INVALID_STATE;
        const auto err = setup_gpio();
        live.state = err == ESP_OK ? State::off : State::fault;
        live.last_error = err; dirty = true;
        publish_status(); scheduler::wake();
        return err;
    }
    void loop(){
        if(live.state == State::uninitialized) return;
        auto m = read_mailbox();
        if(live.state == State::fault && m.retry){
            const auto e = power_down();
            if(e == ESP_OK){ live.state = State::off; live.last_error = live.transport_error = ESP_OK; live.bosch_error = 0; }
            else { live.last_error = e; dirty = true; }
        }
        if(live.state == State::off && m.desired && (!live.capabilities_known || (m.desired & live.supported) || m.retry)){
            if(!start(m)){ fault(); publish_status(); return; }
        }
        if(live.state == State::starting){
            if(!m.desired){
                cancel_raw(SampleState::cancelled, false);
                const auto e = power_down();
                if(e != ESP_OK){ error("cancel startup", e); fault(); }
                else live.state = State::off;
            }else if(!boot_pass()){ fault(); }
        }
        if(live.state == State::ready && !ready_pass(m)) fault();
        if(live.state == State::off || live.state == State::fault){
            if(m.refresh != live.refresh_completed){
                refresh_in_progress = m.refresh;
                finish_refresh(live.state == State::fault ? live.last_error : ESP_ERR_INVALID_STATE);
            }
            // Complete an unsupported raw request even when all other functions are off.
            if(live.state == State::off && live.capabilities_known){
                for(const auto &d : definitions) if(is_raw(d.feature) && (m.desired & bit(d.feature)) && !(live.supported & bit(d.feature))){
                    sample(d.feature).state = SampleState::unsupported;
                    complete_raw(d.feature, m.raw_token[raw_index(d.feature)]); dirty = true;
                }
            }
        }
        publish_status();
    }
    bool request_enabled(Feature feature, bool enabled){
        const auto b = bit(feature); if(!b) return false;
        portENTER_CRITICAL(&lock);
        const bool available = cached.state != State::uninitialized;
        bool changed = false;
        if(available){
            changed = bool(mailbox.desired & b) != enabled;
            if(changed){
                if(enabled) mailbox.desired |= b; else mailbox.desired &= ~b;
                if(is_raw(feature)) ++mailbox.raw_token[raw_index(feature)];
                cached.requested = mailbox.desired;
            }
        }
        portEXIT_CRITICAL(&lock);
        if(changed) scheduler::wake();
        return available;
    }
    bool request_refresh(){
        portENTER_CRITICAL(&lock);
        const bool accepted = cached.state != State::uninitialized && mailbox.desired != 0 && cached.state != State::fault;
        if(accepted) ++mailbox.refresh;
        portEXIT_CRITICAL(&lock);
        if(accepted) scheduler::wake();
        return accepted;
    }
    bool request_retry(){
        portENTER_CRITICAL(&lock);
        const bool accepted = cached.state == State::fault || cached.state == State::off;
        if(accepted) mailbox.retry = true;
        portEXIT_CRITICAL(&lock);
        if(accepted) scheduler::wake();
        return accepted;
    }
    Status get_status(){
        portENTER_CRITICAL(&lock); const auto result = cached; portEXIT_CRITICAL(&lock); return result;
    }
    FifoDiagnostics get_fifo_diagnostics(){
#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
        // Snapshot under the existing lock so the ISR field cannot race.
        portENTER_CRITICAL(&lock);
        const auto result = fifo_diagnostics;
        portEXIT_CRITICAL(&lock);
        return result;
#else
        return {};
#endif
    }
}
