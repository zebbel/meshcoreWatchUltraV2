#include "CST9217.h"
#include "Board.h"
#include "XL9555.h"
#include "AXP2101.h"
#include "Scheduler.h"
#include "EventBus.h"
#include "esp_sleep.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// CST92xx register/report protocol adapted from SensorLib TouchDrvCST92xx
// (MIT, copyright 2024 Lewis He). See LICENSE.SensorLib and docs/CST9217.md.
namespace hardware::cst9217 {
    namespace {
        constexpr char tag[] = "CST9217";
        constexpr uint8_t address = 0x1a; // 0x5a belongs to the board haptic IC.
        constexpr auto irq = board::pins::touch_irq;
        constexpr int io_timeout_ms = 25;
        constexpr int64_t retry_us = 20000;
        constexpr uint8_t max_failures = 3;
        constexpr uint8_t max_low_reports = 8;
        constexpr uint8_t max_invalid_reports = 8;
        constexpr int64_t recovery_initial_us = 1000000;
        constexpr int64_t recovery_max_us = 60000000;
        constexpr int64_t recovery_stable_us = 10000000;
        constexpr int64_t invalid_log_interval_us = 5000000;
        constexpr uint16_t portrait_width = 410, portrait_height = 502;
        i2c_master_dev_handle_t dev = nullptr;
        bool irq_configured = false, handler_added = false, wake_enabled = false;
        bool servicing = false;
        uint8_t failures = 0, low_reports = 0, invalid_streak = 0, primary_id = 0xff;
        bool discard_until_release = false;
        int64_t next_read_us = 0, next_recovery_us = 0;
        int64_t recovery_delay_us = recovery_initial_us, recovered_at_us = -1;
        int64_t next_invalid_log_us = 0;
        Status current{}; // Main only.
        portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
        Status published{};
        Mode requested = Mode::wake_only;
        bool mode_pending = false;
        bool irq_pending = false;

        void publish_status() {
            ++current.revision;
            portENTER_CRITICAL(&mux);
            published = current;
            portEXIT_CRITICAL(&mux);
        }
        template<class Event> void notify(const Event &event) {
            if(!events::publish(event)) {
                ++current.dropped_events;
                publish_status();
            }
        }
        void release_contact() {
            primary_id = 0xff;
            if(!current.pressed) return;
            current.pressed = false;
            publish_status();
            notify(events::TouchReleased{current.x, current.y});
        }
        void settle(unsigned ms) { vTaskDelay(pdMS_TO_TICKS(ms) + 1); }
        uint16_t le16(const uint8_t *p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
        uint32_t le32(const uint8_t *p) { return uint32_t(le16(p)) | (uint32_t(le16(p+2)) << 16); }
        esp_err_t write_reg(uint16_t reg) {
            const uint8_t b[] = {uint8_t(reg >> 8), uint8_t(reg)};
            return i2c_master_transmit(dev, b, sizeof(b), io_timeout_ms);
        }
        esp_err_t read_reg(uint16_t reg, uint8_t *data, size_t size) {
            const uint8_t b[] = {uint8_t(reg >> 8), uint8_t(reg)};
            // Match the board vendor's SensorCommArduino_I2C default:
            // STOP after the register selector, then a separate read.
            // Main exclusively owns this device; other addresses on the
            // shared bus may interleave without changing this selector.
            auto e = i2c_master_transmit(dev, b, sizeof(b), io_timeout_ms);
            if(e == ESP_OK) e = i2c_master_receive(dev, data, size, io_timeout_ms);
            return e;
        }
        esp_err_t read_mode(uint8_t wanted) {
            uint8_t b[4]{};
            const auto e = read_reg(0x0002, b, wanted == 0x1e ? 4 : 2);
            if(e != ESP_OK) return e;
            if(b[1] != wanted) {
                ESP_LOGW(tag, "Mode readback 0x0002: expected=0x%02x actual=0x%02x", unsigned(wanted), unsigned(b[1]));
                return ESP_ERR_INVALID_RESPONSE;
            }
            return ESP_OK;
        }
        esp_err_t select_mode(uint16_t reg) {
            // Vendor mode-entry handshake. Never probe the bootloader at 0x5a.
            esp_err_t e = ESP_ERR_INVALID_RESPONSE;
            for(unsigned attempt=0; attempt<3; ++attempt) {
                e = write_reg(0xd11e);
                if(e == ESP_OK) e = write_reg(0xd11e);
                if(e == ESP_OK) e = read_mode(0x1e);
                if(e == ESP_OK) break;
                if(attempt != 2) settle(200);
            }
            if(e == ESP_OK) e = write_reg(reg);
            if(e == ESP_OK) e = read_mode(uint8_t(reg));
            if(e == ESP_OK) settle(10);
            return e;
        }
        void irq_handler(void *) {
            // Level interrupt is masked until Main acknowledges the report.
            gpio_intr_disable(irq);
            portENTER_CRITICAL_ISR(&mux);
            irq_pending = true;
            portEXIT_CRITICAL_ISR(&mux);
            scheduler::wake_from_isr();
        }
        bool take_irq() {
            portENTER_CRITICAL(&mux);
            const bool pending = irq_pending;
            irq_pending = false;
            portEXIT_CRITICAL(&mux);
            return pending;
        }
        esp_err_t mask_wake() {
            if(!wake_enabled) return ESP_OK;
            const auto e = gpio_wakeup_disable(irq);
            if(e == ESP_OK) wake_enabled = false;
            return e;
        }
        esp_err_t mask_irq() {
            const auto e = irq_configured ? gpio_intr_disable(irq) : ESP_OK;
            const auto w = mask_wake();
            return e != ESP_OK ? e : w;
        }
        esp_err_t arm_wake() {
            if(wake_enabled) return ESP_OK;
            const auto e = gpio_wakeup_enable(irq, GPIO_INTR_LOW_LEVEL);
            if(e != ESP_OK) return e;
            wake_enabled = true;
            // Global wake source is shared; do not disable it on touch sleep.
            return esp_sleep_enable_gpio_wakeup();
        }
        esp_err_t arm_irq() {
            const auto e = arm_wake();
            return e == ESP_OK ? gpio_intr_enable(irq) : e;
        }
        void schedule_recovery_backoff() {
            next_recovery_us = scheduler::now_us() + recovery_delay_us;
            scheduler::request_deadline(next_recovery_us);
            ESP_LOGW(tag, "Touch recovery retry in %lu s",
                     static_cast<unsigned long>(recovery_delay_us / 1000000));
            recovery_delay_us = recovery_delay_us < recovery_max_us / 2
                ? recovery_delay_us * 2 : recovery_max_us;
        }
        esp_err_t fault(esp_err_t reason) {
            const bool new_fault = current.state != State::fault;
            // Do not turn a finger that was held across a controller reset
            // into a new press. An observed neutral report ends suppression.
            discard_until_release |= current.pressed;
            const auto masked = mask_irq();
            take_irq();
            servicing = false;
            failures = low_reports = invalid_streak = 0;
            current.state = State::fault;
            current.last_error = reason;
            // WatchUI sees a fault/invalid snapshot, not a valid release.
            // Preserve the existing core release hint for a held contact.
            release_contact();
            publish_status();
            ESP_LOGE(tag,"Touch fault: %s; IRQ cleanup=%s; automatic recovery enabled",
                     esp_err_to_name(reason),esp_err_to_name(masked));
            if(new_fault) {
                const auto now = scheduler::now_us();
                // A reset may identify successfully but still fault again,
                // e.g. a stuck IRQ. Rate-limit these rapid re-faults as well.
                if(recovered_at_us >= 0 && now - recovered_at_us < recovery_stable_us) {
                    schedule_recovery_backoff();
                } else {
                    recovery_delay_us = recovery_initial_us;
                    next_recovery_us = now;
                    scheduler::request_deadline(next_recovery_us);
                }
            }
            return reason;
        }
        esp_err_t create_transport() {
            if(!dev) {
                i2c_device_config_t cfg{};
                cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
                cfg.device_address = address;
                cfg.scl_speed_hz = 100000;
                const auto e = i2c_master_bus_add_device(board::i2c_bus(), &cfg, &dev);
                if(e != ESP_OK) return e;
            }
            if(!irq_configured) {
                gpio_config_t cfg{};
                cfg.pin_bit_mask = 1ULL << irq;
                cfg.mode = GPIO_MODE_INPUT;
                cfg.pull_up_en = GPIO_PULLUP_ENABLE;
                cfg.intr_type = GPIO_INTR_DISABLE;
                auto e = gpio_config(&cfg);
                if(e == ESP_OK) e = gpio_sleep_sel_dis(irq);
                if(e == ESP_OK) e = gpio_set_intr_type(irq, GPIO_INTR_LOW_LEVEL);
                if(e != ESP_OK) return e;
                irq_configured = true;
            }
            if(!handler_added) {
                const auto e = gpio_isr_handler_add(irq, irq_handler, nullptr);
                if(e != ESP_OK) return e;
                handler_added = true;
                const auto disabled = gpio_intr_disable(irq);
                if(disabled != ESP_OK) return disabled;
            }
            return ESP_OK;
        }
        esp_err_t reset_and_identify() {
            auto e = xl9555::set_touch_reset(false);
            if(e != ESP_OK) return e;
            settle(20);
            e = xl9555::set_touch_reset(true);
            if(e != ESP_OK) return e;
            settle(60);
            e = write_reg(0xd101);
            if(e != ESP_OK) return e;
            settle(10);
            uint8_t b[8]{};
            e = read_reg(0xd1fc, b, 4);
            if(e != ESP_OK) { ESP_LOGE(tag, "Read 0xD1FC failed: %s", esp_err_to_name(e)); return e; }
            const uint32_t checkcode = le32(b);
            if((checkcode & 0xffff0000U) != 0xcaca0000U) {
                ESP_LOGE(tag, "Invalid identification at 0xD1FC: checkcode=0x%08lx expected=0xCACAxxxx", static_cast<unsigned long>(checkcode));
                return ESP_ERR_INVALID_RESPONSE;
            }
            e = read_reg(0xd1f8, b, 4);
            if(e != ESP_OK) { ESP_LOGE(tag, "Read 0xD1F8 failed: %s", esp_err_to_name(e)); return e; }
            const uint16_t w = le16(b), h = le16(b+2);
            e = read_reg(0xd204, b, 4);
            if(e != ESP_OK) { ESP_LOGE(tag, "Read 0xD204 failed: %s", esp_err_to_name(e)); return e; }
            const uint16_t id = le16(b+2);
            // Both supported CST92xx models share the reference report protocol.
            if((id != 0x9217 && id != 0x9220) || !w || !h) {
                ESP_LOGE(tag, "Invalid identification: chip=0x%04x project=0x%04x native=%ux%u (expected CST9217/CST9220, nonzero dimensions)", unsigned(id), unsigned(le16(b)), unsigned(w), unsigned(h));
                return ESP_ERR_INVALID_RESPONSE;
            }
            e = read_reg(0xd208, b, 8);
            if(e != ESP_OK) { ESP_LOGE(tag, "Read 0xD208 failed: %s", esp_err_to_name(e)); return e; }
            const uint32_t fw = le32(b);
            if(fw == 0xa5a5a5a5U) {
                ESP_LOGE(tag, "Invalid firmware at 0xD208: missing-firmware sentinel=0x%08lx", static_cast<unsigned long>(fw));
                return ESP_ERR_INVALID_RESPONSE;
            }
            e = select_mode(0xd109);
            if(e != ESP_OK) { ESP_LOGE(tag, "Normal-mode selection failed: %s", esp_err_to_name(e)); return e; }
            current.chip_id = id;
            current.native_width = w;
            current.native_height = h;
            current.firmware_version = fw;
            return ESP_OK;
        }
        esp_err_t sleep_controller() {
            auto e = select_mode(0xd101);
            if(e == ESP_OK) e = write_reg(0xd105);
            return e;
        }
        void publish_mode(Mode mode) {
            current.mode = mode;
            current.state = mode == Mode::sleeping ? State::sleeping : State::ready;
            current.last_error = ESP_OK;
            if(mode == Mode::sleeping) discard_until_release = false;
            publish_status();
        }
        esp_err_t reset_to_mode(Mode mode) {
            auto e = mask_irq();
            if(e != ESP_OK) return fault(e);
            take_irq();
            servicing = false;
            failures = low_reports = invalid_streak = 0;
            release_contact();
            // Both display and touch retain ALDO2. Touch also works if panel
            // startup failed before enabling the rail. Never turn it off here.
            e = axp2101::set_power(axp2101::Rail::display, true);
            if(e == ESP_OK) settle(20);
            if(e == ESP_OK) e = create_transport();
            if(e == ESP_OK) e = reset_and_identify();
            // When sleeping is requested, do not briefly arm touch IRQ/wake
            // or publish an intermediate ready state as part of recovery.
            if(e == ESP_OK) e = mode == Mode::sleeping ? sleep_controller() : arm_irq();
            if(e != ESP_OK) return fault(e);
            publish_mode(mode);
            if(mode != Mode::sleeping) scheduler::wake(); // Handle an already low IRQ.
            ESP_LOGI(tag,"%s: chip=0x%04x, I2C=0x%02x, native=%ux%u, fw=0x%08lx, GPIO12 wake=%s, mode=%s",
                     mode == Mode::sleeping ? "Sleeping" : "Ready",
                     unsigned(current.chip_id), unsigned(address), unsigned(current.native_width), unsigned(current.native_height),
                     static_cast<unsigned long>(current.firmware_version), mode == Mode::sleeping ? "off" : "on",
                     mode == Mode::sleeping ? "sleeping" : mode == Mode::active ? "active" : "wake_only");
            return ESP_OK;
        }
        esp_err_t apply_mode(Mode mode) {
            if(current.state == State::ready && mode != Mode::sleeping) {
                // No reset or mode writes when changing active <-> wake-only.
                if(current.mode != mode) { current.mode = mode; publish_status(); }
                return ESP_OK;
            }
            if(current.state == State::sleeping && mode == Mode::sleeping) return ESP_OK;
            if(current.state != State::ready) return reset_to_mode(mode);
            auto e = mask_irq();
            if(e != ESP_OK) return fault(e);
            take_irq();
            servicing = false;
            release_contact();
            e = sleep_controller(); // No touch wake in this mode.
            if(e != ESP_OK) return fault(e);
            publish_mode(mode);
            return ESP_OK;
        }
        esp_err_t recover(Mode mode) {
            ++current.recovery_attempts;
            publish_status();
            ESP_LOGW(tag, "Touch recovery attempt %lu", static_cast<unsigned long>(current.recovery_attempts));
            const auto e = reset_to_mode(mode);
            if(e == ESP_OK) {
                ++current.successful_recoveries;
                recovered_at_us = scheduler::now_us();
                next_recovery_us = 0;
                publish_status();
                ESP_LOGI(tag, "Touch recovery succeeded (%lu/%lu)",
                         static_cast<unsigned long>(current.successful_recoveries),
                         static_cast<unsigned long>(current.recovery_attempts));
            } else {
                schedule_recovery_backoff();
            }
            return e;
        }
        struct Point { uint16_t x=0, y=0; uint8_t id=0xff; };
        enum class ReportKind : uint8_t { valid, malformed, io_error };
        struct ReportResult {
            ReportKind kind;
            esp_err_t error = ESP_OK;
            bool active_contact = false;
        };
        ReportResult reject_report(const char *reason, const uint8_t (&b)[15]) {
            ++current.invalid_reports;
            const auto now = current.sampled_at_us;
            if(now >= next_invalid_log_us) {
                next_invalid_log_us = now + invalid_log_interval_us;
                ESP_LOGW(tag, "Malformed D000 report (%s, total=%lu, GPIO12=%d): "
                         "%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
                         reason, static_cast<unsigned long>(current.invalid_reports), gpio_get_level(irq),
                         unsigned(b[0]), unsigned(b[1]), unsigned(b[2]), unsigned(b[3]), unsigned(b[4]),
                         unsigned(b[5]), unsigned(b[6]), unsigned(b[7]), unsigned(b[8]), unsigned(b[9]),
                         unsigned(b[10]), unsigned(b[11]), unsigned(b[12]), unsigned(b[13]), unsigned(b[14]));
            }
            return {ReportKind::malformed, ESP_ERR_INVALID_RESPONSE};
        }
        ReportResult report() {
            uint8_t b[15]{}; // 2 contacts x 5 bytes + 5 protocol bytes.
            auto e = read_reg(0xd000, b, sizeof(b));
            if(e != ESP_OK) {
                ESP_LOGW(tag, "Touch report D000 read failed: %s", esp_err_to_name(e));
                return {ReportKind::io_error, e};
            }
            const uint8_t ack[] = {0xd0, 0x00, 0xab};
            e = i2c_master_transmit(dev, ack, sizeof(ack), io_timeout_ms);
            if(e != ESP_OK) {
                ESP_LOGW(tag, "Touch report D000AB ACK failed: %s", esp_err_to_name(e));
                return {ReportKind::io_error, e};
            }
            current.sampled_at_us = scheduler::now_us();
            // The read AND ACK succeeded. Empty sentinels, cover gestures
            // and releases yield no pointer; malformed payloads are distinct
            // from transport failures even when the SDK uses the same error.
            Point points[2]{};
            unsigned n = 0;
            if(b[0] != 0xab && b[0] != 0x00) {
                if(b[6] != 0xab) return reject_report("marker", b);
                // The vendor treats cover gestures separately from finger
                // count; count bytes are not contact data for this gesture.
                if(!(b[4] & 0x80)) {
                    const unsigned count = b[5] & 0x7f;
                    if(count > 2) return reject_report("contact count", b);
                    for(unsigned i=0; i<count; ++i) {
                        const auto *p = b + (i == 0 ? 0 : 7);
                        const uint8_t id = p[0] >> 4;
                        const uint8_t event = p[0] & 0x0f;
                        if(event != 0x06) continue; // Only documented active contact.
                        const uint16_t x = (uint16_t(p[1]) << 4) | (p[3] >> 4);
                        const uint16_t y = (uint16_t(p[2]) << 4) | (p[3] & 0x0f);
                        if(id >= 2) return reject_report("contact ID", b);
                        if(x >= portrait_width || y >= portrait_height) return reject_report("coordinates", b);
                        if(n && points[0].id == id) return reject_report("duplicate ID", b);
                        points[n++] = {x,y,id};
                    }
                }
            }
            current.last_error = ESP_OK;
            if(!n) {
                discard_until_release = false;
                if(current.pressed) release_contact(); else publish_status();
                return {ReportKind::valid};
            }
            if(discard_until_release) {
                // It is a real held contact for stuck-low accounting, but
                // never forward it as a new press after recovery.
                publish_status();
                return {ReportKind::valid, ESP_OK, true};
            }
            // Keep the primary finger across report order changes. If it lifts,
            // release before selecting a different finger, never jump a drag.
            const Point &p = n == 2 && points[1].id == primary_id ? points[1] : points[0];
            if(current.pressed && primary_id != p.id) release_contact();
            const bool was_pressed = current.pressed;
            const bool moved = current.x != p.x || current.y != p.y;
            primary_id = p.id;
            current.pressed = true;
            current.x = p.x; current.y = p.y;
            if(!was_pressed) ++current.press_sequence;
            publish_status();
            if(!was_pressed) notify(events::TouchPressed{p.x,p.y});
            else if(moved) notify(events::TouchMoved{p.x,p.y});
            return {ReportKind::valid, ESP_OK, true};
        }
    }

    Status get_status() {
        portENTER_CRITICAL(&mux);
        auto copy = published;
        copy.requested_mode = requested;
        portEXIT_CRITICAL(&mux);
        return copy;
    }
    esp_err_t request_mode(Mode mode) {
        if(mode != Mode::active && mode != Mode::wake_only && mode != Mode::sleeping) return ESP_ERR_INVALID_ARG;
        portENTER_CRITICAL(&mux);
        requested = mode;
        mode_pending = true;
        portEXIT_CRITICAL(&mux);
        scheduler::wake();
        return ESP_OK;
    }
    esp_err_t init() {
        if(current.state == State::ready || current.state == State::sleeping) return ESP_OK;
        if(current.state == State::fault) return recover(get_status().requested_mode);
        return reset_to_mode(Mode::wake_only);
    }
    void loop() {
        Mode mode;
        portENTER_CRITICAL(&mux);
        const bool changed = mode_pending;
        mode = requested;
        mode_pending = false;
        portEXIT_CRITICAL(&mux);
        if(current.state == State::fault) {
            if(changed || scheduler::now_us() >= next_recovery_us) recover(mode);
            else scheduler::request_deadline(next_recovery_us);
            // Publish the recovery result before servicing any next report.
            return;
        }
        if(changed && apply_mode(mode) != ESP_OK) return;
        if(current.state != State::ready) return;
        const auto now = scheduler::now_us();
        if(!servicing) {
            if(!take_irq() && gpio_get_level(irq) != 0) return;
            auto e = mask_irq(); // Avoid a stuck asserted pin preventing light sleep during retry.
            if(e != ESP_OK) { fault(e); return; }
            servicing = true;
            next_read_us = now;
        }
        if(now < next_read_us) { scheduler::request_deadline(next_read_us); return; }
        const auto result = report();
        if(result.kind == ReportKind::io_error) {
            low_reports = invalid_streak = 0;
            ++current.io_failures;
            current.sampled_at_us = scheduler::now_us();
            current.last_error = result.error;
            publish_status(); // Invalidates the existing contact in WatchUI.
            if(++failures >= max_failures) {
                ESP_LOGE(tag, "Touch I2C failed %u consecutive times; last=%s, GPIO12=%d",
                         unsigned(failures), esp_err_to_name(result.error), gpio_get_level(irq));
                fault(result.error);
                return;
            }
            // No successful ACK: the transport may need another attempt.
        } else {
            failures = 0;
            if(result.kind == ReportKind::malformed) {
                // Publish an invalid snapshot rather than fabricating a
                // release. The UI tracker cancels and waits for valid release.
                current.last_error = result.error;
                publish_status();
                if(++invalid_streak >= max_invalid_reports) {
                    ESP_LOGE(tag, "Touch discarded %u consecutive malformed ACKed reports", unsigned(invalid_streak));
                    fault(result.error);
                    return;
                }
            } else {
                invalid_streak = 0;
            }
            // Both valid and malformed reports have been acknowledged. If
            // the line is high, there is no outstanding level interrupt:
            // rearm immediately rather than reading the old report again.
            if(gpio_get_level(irq) != 0) {
                servicing = false;
                low_reports = 0;
                // Preserve pending notifications that raced with the ACK.
                const auto armed = arm_irq();
                if(armed != ESP_OK) fault(armed);
                return;
            }
            // A valid held contact (including one suppressed after reset)
            // may keep IRQ low. Only count reports without a valid contact.
            if(result.active_contact) {
                low_reports = 0;
            } else if(++low_reports >= max_low_reports) {
                ESP_LOGE(tag, "GPIO12 stayed low after %u acknowledged reports without an active contact",
                         unsigned(low_reports));
                fault(ESP_ERR_TIMEOUT);
                return;
            }
        }
        next_read_us = scheduler::now_us() + retry_us;
        scheduler::request_deadline(next_read_us);
    }
}
