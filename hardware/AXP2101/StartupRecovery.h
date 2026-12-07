#pragma once

#include "esp_err.h"
#include "AXP2101KeyPolicy.h"
#include "AXP2101SleepPolicy.h"
#include <stdint.h>
#include <stddef.h>

namespace hardware::axp2101::detail {
    // Main-only, before any other I2C device/worker is initialized. Never use
    // this recovery on a live shared bus. No transaction-level replay of gauge
    // model data (the gauge uses an auto-incrementing data port).
    constexpr unsigned startup_attempts = 3;
    struct StartupResult {
        esp_err_t error = ESP_OK;
        const char *step = "ready";
        uint8_t reg = 0;
    };
    template<class Read, class Write, class Update, class Model>
    StartupResult configure_startup(Read read, Write write, Update update, Model model){
        uint8_t id = 0;
        auto e = read(0x03, &id, 1);
        if(e != ESP_OK) return {e, "chip ID read", 0x03};
        if(id != 0x4A) return {ESP_ERR_INVALID_RESPONSE, "chip ID mismatch", 0x03};
        // Never configure rails until this attempt has verified the PMU ID.
        e = update(0x90, 0xBF, 0);
        if(e != ESP_OK) return {e, "peripheral rails", 0x90};
        constexpr uint8_t regs[] = {0x92,0x93,0x94,0x95,0x96,0x97,0x99};
        for(uint8_t reg : regs){
            e = update(reg, 0x1F, reg == 0x95 ? 13 : 28);
            if(e != ESP_OK) return {e, "rail voltage", reg};
        }
        uint8_t key_reg = 0;
        e = configure_key_policy([&](uint8_t reg, uint8_t mask, uint8_t value){
            key_reg = reg; return update(reg, mask, value);
        });
        if(e != ESP_OK) return {e, "POWER key policy", key_reg};
        e = update(0x18, 0x08, 0x08);
        if(e != ESP_OK) return {e, "PMU configuration", 0x18};
        e = update(0x68, 0x01, 0x01);
        if(e != ESP_OK) return {e, "PMU configuration", 0x68};
        e = update(0x30, 0x05, 0x05);
        if(e != ESP_OK) return {e, "PMU configuration", 0x30};
        model(); // Optional existing gauge setup; caller admits it at most once per boot.
        constexpr uint8_t irq_banks[] = {0x40,0x41,0x42};
        for(uint8_t reg : irq_banks){
            e = write(reg, 0);
            if(e != ESP_OK) return {e, "IRQ mask", reg};
        }
        // Existing W1C policy: clear owned status only, before runtime begins.
        e = write(irq_status_register, owned_irq_mask);
        if(e != ESP_OK) return {e, "IRQ status clear", irq_status_register};
        e = write(irq_enable_register, owned_irq_mask);
        if(e != ESP_OK) return {e, "IRQ enable", irq_enable_register};
        constexpr uint8_t irq_regs[] = {0x40, irq_enable_register, 0x42};
        for(uint8_t reg : irq_regs){
            uint8_t mask = 0;
            e = read(reg, &mask, 1);
            if(e != ESP_OK) return {e, "IRQ mask read", reg};
            if(mask != (reg == irq_enable_register ? owned_irq_mask : 0))
                return {ESP_ERR_INVALID_RESPONSE, "IRQ mask mismatch", reg};
        }
        return {};
    }
    inline bool startup_retryable(esp_err_t error){
        return error == ESP_ERR_TIMEOUT || error == ESP_ERR_INVALID_RESPONSE || error == ESP_FAIL;
    }
    template<class Attempt, class Recover, class Report>
    StartupResult recover_startup(Attempt attempt, Recover recover, Report report){
        for(unsigned n = 1; n <= startup_attempts; ++n){
            const auto result = attempt();
            if(result.error == ESP_OK) return result;
            report(n, result);
            if(n == startup_attempts || !startup_retryable(result.error)) return result;
            // Even if bus reset reports failure, the next attempt must begin
            // with a fresh verified chip ID before any configuration writes.
            recover(n);
        }
        return {ESP_FAIL, "retry budget", 0}; // Defensive; loop always returns.
    }
}
