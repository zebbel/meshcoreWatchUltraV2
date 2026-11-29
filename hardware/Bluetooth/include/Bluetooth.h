#pragma once
#include "esp_err.h"
#include <stdint.h>
#include <stddef.h>

namespace hardware::bluetooth {
    constexpr size_t max_consumers = 2;
    constexpr size_t max_name_length = 31;
    enum class State : uint8_t { off, starting, idle, advertising, connected, authenticated, stopping, fault };
    struct Config {
        const char *device_name;
        uint32_t pairing_pin = 0; // 0: generate random six-digit PIN. Other: 100000..999999.
    };
    struct Status {
        State state = State::off;
        uint16_t mtu = 23;
        uint32_t active_pairing_pin = 0; // Sensitive; never log in production.
        uint32_t connection_generation = 0;
        size_t active_consumers = 0;
        bool encrypted = false;
        bool authenticated = false;
    };
    // Task context only. Configure/register while off, after foundation init.
    // Configuration is shared, copied, and retained across stack restarts.
    esp_err_t configure(const Config &config);
    esp_err_t request(const char *consumer);
    esp_err_t release(const char *consumer);
    Status get_status();
}
