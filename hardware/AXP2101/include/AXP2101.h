#pragma once

#include "esp_err.h"
#include <stdint.h>

namespace hardware::axp2101 {
    enum class Rail : uint8_t { sd = 0, display = 1, lora = 2, sensor = 3, gps = 4, speaker = 5, nfc = 7 };

    // UI explanation only; shutdown authorization still uses the separate
    // conservative veto and Main-owned fresh interlocks.
    enum class ShutdownPower : uint8_t { unavailable, checking, external, battery };
    struct BatteryState {
        uint8_t percentage = 0;
        uint16_t voltage_mv = 0;
        bool charging = false;
        bool charger_connected = false; // Normal charger indication (VBUS good and not VINDPM).
        bool battery_present = false;
        bool valid = false; // Status registers read successfully.
        bool percentage_valid = false;
        bool voltage_valid = false;
        int64_t sampled_at_us = 0;
        // Conservative safety indication; meaningful only when valid.
        // Do not use this flag for the display stay-awake policy.
        bool external_power_possible = true; // Fail closed; shutdown eligibility veto.
        // Independent, fail-closed light-sleep decision; never use alone for shutdown.
        bool sleep_guard_required = true;
        uint8_t raw_status0 = 0, raw_status1 = 0;
        uint16_t vbus_mv = 0;
        bool vbus_valid = false;
        // Distinguish a failed I2C read from a successfully read unavailable ADC code.
        bool vbus_read_ok = false;
        uint8_t raw_vbus_high = 0, raw_vbus_low = 0;
        ShutdownPower shutdown_power = ShutdownPower::unavailable;
    };

    // Observed PMU flags, not a direct level register or exact edge history.
    struct PowerKeyState {
        bool level_known = false;
        bool pressed = false;
        uint32_t press_sequence = 0;
        uint32_t release_sequence = 0;
        uint32_t short_sequence = 0;
        uint32_t long_sequence = 0;
        uint32_t dropped_events = 0;
        int64_t observed_at_us = 0;
    };
    PowerKeyState get_power_key_state(); // Task-safe cached copy.

    // Published events (EventBus: events/HardwareEvents.h):
    // events::ChargerConnected / ChargerDisconnected: observed valid charger_connected transition.
    //     Empty payload. Initial state is pulled; rapid transitions may coalesce.
    // events::PowerKeyShortPressed: PMU short-key interrupt, empty payload.
    //     Existing compatibility event; rejected short/charger publications retry.
    // ButtonPressed/Released/LongPressed(power): observed hardware flags, best
    // effort hints; recover counts/state via get_power_key_state(). No fake edges.
    // Events are queued from Main, never from ISR.
    // Hardware IRQ flags can coalesce repeated physical presses before acknowledgement.
    void init(bool usb_host_connected); // Initial native USB observation from System.
    void loop();
    // Main only: host edge is a refresh hint, never a charger-state override.
    void request_usb_refresh(bool host_connected);
    // Boot-local diagnostics; Main only. No extra PMU I2C transaction.
    struct PowerDiagnostics {
        uint32_t irq_callbacks = 0, irq_services = 0, irq_failures = 0, rearms = 0;
        uint32_t vbus_insert = 0, vbus_remove = 0, host_changes = 0;
        uint32_t samples_startup = 0, samples_irq = 0, samples_usb = 0,
                 samples_scheduled = 0, samples_settle = 0;
        uint8_t raw48 = 0, raw49 = 0, raw4a = 0;
        uint8_t last_vbus48 = 0, last_vbus49 = 0, last_vbus4a = 0;
        int64_t last_vbus_irq_us = 0;
        bool irq_flags_valid = false, irq_armed = false, irq_pending = false;
        bool irq_retry = false, gpio7_high = false;
        bool host_known = false, host_connected = false, host_match_known = false;
        uint8_t vbus_evidence = 0; // 0 unknown, 1 removal pending, 2 removed, 3 inserted, 4 ambiguous, 5 cold battery
        int64_t host_edge_us = 0, host_match_latency_us = 0;
        uint8_t last_sample_reason = 0; // 0 startup, 1 IRQ, 2 USB, 3 scheduled, 4 settle
    };
    PowerDiagnostics get_power_diagnostics();
    // Main only; after System has successfully applied the PMU lock decision.
    // Diagnostic-only; no changes to the lock or the cached power state.
    void record_applied_sleep_guard(bool held);
    // Main only, connected BOOT; bounded boot-local trace, no I2C or writes.
    void log_power_history();

    // Task context; rail register read/modify/write is serialized.
    esp_err_t set_power(Rail rail, bool enabled);
    // Reads actual hardware; use error-returning form to distinguish failure from off.
    esp_err_t get_power(Rail rail, bool &enabled);
    bool is_power_enabled(Rail rail);
    // Thread-safe cached copy; no I2C transaction.
    BatteryState get_battery_state();
    // Main only, after all application I/O is quiescent. Requests PMU
    // power-off (not sleep). An ACK to the register write is not proof of off.
    esp_err_t power_off();
    esp_err_t validate_shutdown_power(); // Main only, fresh read before accepting drain.
}
