#pragma once

#include "esp_err.h"
#include <stdint.h>

namespace hardware::axp2101 {
    enum class Rail : uint8_t { sd = 0, display = 1, lora = 2, sensor = 3, gps = 4, speaker = 5, nfc = 7 };

    struct BatteryState {
        uint8_t percentage = 0;
        uint16_t voltage_mv = 0;
        bool charging = false;
        bool charger_connected = false;
        bool battery_present = false;
        bool valid = false; // Status registers read successfully.
        bool percentage_valid = false;
        bool voltage_valid = false;
        int64_t sampled_at_us = 0;
    };

    // Published events (EventBus: events/HardwareEvents.h):
    // events::ChargerConnected / ChargerDisconnected: observed valid VBUS transition.
    //     Empty payload. Initial state is pulled; rapid transitions may coalesce.
    // events::PowerKeyShortPressed: PMU short-key interrupt, empty payload.
    //     Not a physical press/release pair. Buttons will interpret this occurrence.
    // Events are queued from Main, never from ISR. Rejected publications are retried.
    // Hardware IRQ flags can coalesce repeated physical presses before acknowledgement.
    void init();
    void loop();

    // Task context; rail register read/modify/write is serialized.
    esp_err_t set_power(Rail rail, bool enabled);
    // Reads actual hardware; use error-returning form to distinguish failure from off.
    esp_err_t get_power(Rail rail, bool &enabled);
    bool is_power_enabled(Rail rail);
    // Thread-safe cached copy; no I2C transaction.
    BatteryState get_battery_state();
    // Task context, after all application I/O is quiescent. Requests PMU
    // power-off (not sleep). An ACK to the register write is not proof of off.
    esp_err_t power_off();
}
