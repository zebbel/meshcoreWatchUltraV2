#include "Buttons.h"
#include "AXP2101.h"
#include "Board.h"
#include "EventBus.h"
#include "Scheduler.h"

#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"

namespace hardware::buttons {
    namespace {
        constexpr char tag[] = "Buttons";
        constexpr auto pin = board::pins::boot_button;
        constexpr int64_t debounce_us = 30000;
        portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
        KeyState boot{};
        esp_err_t boot_error = ESP_OK;
        bool irq_pending = false; // Protected by lock, shared with ISR.
        bool installed = false;
        bool ready = false; // Main only.
        bool candidate = false;
        bool settling = false;
        int64_t deadline = 0;

        void irq_handler(void *) {
            // Level interrupt is one-shot until Main rearms the opposite level.
            gpio_intr_disable(pin);
            portENTER_CRITICAL_ISR(&lock);
            irq_pending = true;
            portEXIT_CRITICAL_ISR(&lock);
            scheduler::wake_from_isr();
        }

        bool take_irq() {
            portENTER_CRITICAL(&lock);
            const bool pending = irq_pending;
            irq_pending = false;
            portEXIT_CRITICAL(&lock);
            return pending;
        }

        esp_err_t arm(bool pressed) {
            // ESP32-S3 GPIO wake and runtime interrupt share the trigger type.
            // Wait for release (HIGH) if held, press (LOW) otherwise. Never use
            // ANYEDGE together with a level-triggered GPIO sleep wake source.
            auto err = gpio_intr_disable(pin);
            const auto trigger = pressed ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL;
            if(err == ESP_OK) err = gpio_set_intr_type(pin, trigger);
            if(err == ESP_OK) err = gpio_wakeup_enable(pin, trigger);
            if(err == ESP_OK) err = gpio_intr_enable(pin);
            return err;
        }

        esp_err_t fail(esp_err_t err) {
            ready = false;
            settling = false;
            gpio_intr_disable(pin);
            gpio_wakeup_disable(pin);
            if(installed) {
                gpio_isr_handler_remove(pin);
                installed = false;
            }
            portENTER_CRITICAL(&lock);
            boot_error = err;
            boot.level_known = false;
            irq_pending = false;
            portEXIT_CRITICAL(&lock);
            ESP_LOGE(tag, "BOOT unavailable: %s; POWER remains PMU-owned", esp_err_to_name(err));
            return err;
        }

        void commit(bool pressed, int64_t now) {
            bool changed = false;
            portENTER_CRITICAL(&lock);
            if(boot.level_known && boot.pressed != pressed) {
                changed = true;
                if(pressed) ++boot.press_sequence;
                else ++boot.release_sequence;
            }
            boot.pressed = pressed;
            boot.level_known = true;
            boot.observed_at_us = now;
            portEXIT_CRITICAL(&lock);
            // Initial debounced state is a baseline, not a synthetic press.
            if(changed) {
                const bool accepted = pressed ? events::publish(events::ButtonPressed{events::ButtonId::boot})
                                              : events::publish(events::ButtonReleased{events::ButtonId::boot});
                if(!accepted) {
                    portENTER_CRITICAL(&lock);
                    ++boot.dropped_events;
                    portEXIT_CRITICAL(&lock);
                }
            }
        }
    }

    esp_err_t init() {
        if(ready) return ESP_OK;
        gpio_config_t cfg{};
        cfg.pin_bit_mask = 1ULL << pin;
        cfg.mode = GPIO_MODE_INPUT;
        cfg.pull_up_en = GPIO_PULLUP_ENABLE;
        cfg.intr_type = GPIO_INTR_DISABLE;
        auto err = gpio_config(&cfg);
        if(err == ESP_OK) err = gpio_sleep_sel_dis(pin);
        if(err == ESP_OK) err = esp_sleep_enable_gpio_wakeup();
        if(err == ESP_OK) {
            err = gpio_isr_handler_add(pin, irq_handler, nullptr);
            installed = err == ESP_OK;
        }
        if(err != ESP_OK) return fail(err);
        candidate = gpio_get_level(pin) == 0;
        err = arm(candidate);
        if(err != ESP_OK) return fail(err);
        portENTER_CRITICAL(&lock);
        boot_error = ESP_OK;
        portEXIT_CRITICAL(&lock);
        settling = true;
        deadline = scheduler::now_us() + debounce_us;
        ready = true;
        scheduler::wake();
        ESP_LOGI(tag, "Ready: BOOT GPIO0 active-low, debounce=30 ms, level wake; POWER via AXP2101 IRQ");
        return ESP_OK;
    }

    void loop() {
        if(!ready) return;
        const auto now = scheduler::now_us();
        const bool pending = take_irq();
        if(pending || (settling && now >= deadline)) {
            const bool raw = gpio_get_level(pin) == 0;
            if(pending || raw != candidate) {
                candidate = raw;
                const auto err = arm(candidate);
                if(err != ESP_OK) { fail(err); return; }
                settling = true;
                deadline = scheduler::now_us() + debounce_us;
            } else {
                // A new ISR may have arrived after take_irq(). Do not commit
                // a stale sample in that case; retained notification re-enters.
                portENTER_CRITICAL(&lock);
                const bool interrupted = irq_pending;
                portEXIT_CRITICAL(&lock);
                if(!interrupted) {
                    settling = false;
                    commit(candidate, now);
                } else {
                    deadline = scheduler::now_us() + debounce_us;
                }
            }
        }
        if(settling) scheduler::request_deadline(deadline);
    }

    Status get_status() {
        Status result{};
        portENTER_CRITICAL(&lock);
        result.boot = boot;
        result.boot_error = boot_error;
        portEXIT_CRITICAL(&lock);
        const auto p = axp2101::get_power_key_state();
        result.power = {p.level_known, p.pressed, p.press_sequence, p.release_sequence,
                        p.short_sequence, p.long_sequence, p.dropped_events, p.observed_at_us};
        return result;
    }
}
