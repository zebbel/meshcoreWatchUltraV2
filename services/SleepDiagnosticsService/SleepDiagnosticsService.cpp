#include "SleepDiagnosticsService.h"
#include "AXP2101.h"
#include "System.h"
#include "Scheduler.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include <algorithm>

namespace services::sleep_diagnostics_service {
namespace {
    namespace axp = hardware::axp2101;
    namespace locks = power_lock_diagnostics;
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    Status totals{};
    bool initialized = false, measuring = false, power_known = false, external = false;
    bool retry_registration = false;
    bool entry_recorded = false;
    int64_t window_start = 0;

    uint64_t delta(int64_t now, int64_t then) {
        return now > then ? static_cast<uint64_t>(now - then) : 0;
    }
    void reconcile_locked() {
        const bool next = totals.enabled && totals.callbacks_registered &&
                         totals.last_error == ESP_OK && totals.display_asleep && totals.battery_only;
        if (next != measuring) {
            entry_recorded = false;
            if (next) {
                window_start = locks::begin_window();
                ++totals.windows;
            } else {
                totals.measured_us += delta(locks::end_window(), window_start);
            }
            measuring = next;
        }
        if (!totals.enabled) totals.phase = Phase::disabled;
        else if (totals.last_error != ESP_OK) totals.phase = Phase::fault;
        else if (!totals.callbacks_registered) totals.phase = Phase::starting;
        else if (!totals.display_asleep) totals.phase = Phase::display_on;
        else if (external) totals.phase = Phase::external_power;
        else if (!power_known) totals.phase = Phase::power_unknown;
        else totals.phase = Phase::measuring;
    }
    constexpr uint32_t bit(esp_sleep_wakeup_cause_t c) { return uint32_t{1} << unsigned(c); }
    esp_err_t enter(int64_t expected, void *) {
        portENTER_CRITICAL(&mux);
        entry_recorded = measuring;
        if (measuring) {
            ++totals.opportunities;
            if (expected > 0) totals.expected_us += static_cast<uint64_t>(expected);
        }
        portEXIT_CRITICAL(&mux);
        return ESP_OK;
    }
    esp_err_t exit(int64_t elapsed, void *) {
        portENTER_CRITICAL(&mux);
        if (!measuring || !entry_recorded) {
            portEXIT_CRITICAL(&mux);
            return ESP_OK;
        }
        entry_recorded = false;
        if (elapsed <= 0) {
            ++totals.skipped;
        } else {
            const auto us = static_cast<uint64_t>(elapsed);
            const uint32_t mask = esp_sleep_get_wakeup_causes() & ~bit(ESP_SLEEP_WAKEUP_UNDEFINED);
            if (!mask) {
                ++totals.ambiguous;
                totals.ambiguous_us += us;
            } else {
                ++totals.known_wakes;
                totals.known_sleep_us += us;
                totals.longest_sleep_us = std::max(totals.longest_sleep_us, us);
                if (!totals.shortest_sleep_us || us < totals.shortest_sleep_us) totals.shortest_sleep_us = us;
                if (us < 10000) ++totals.lt10ms;
                else if (us < 50000) ++totals.lt50ms;
                else if (us < 100000) ++totals.lt100ms;
                else if (us < 500000) ++totals.lt500ms;
                else ++totals.ge500ms;
                constexpr auto timer_bit = bit(ESP_SLEEP_WAKEUP_TIMER);
                constexpr auto gpio_bit = bit(ESP_SLEEP_WAKEUP_GPIO);
                constexpr auto bt_bit = bit(ESP_SLEEP_WAKEUP_BT);
                constexpr auto usb_bit = bit(ESP_SLEEP_WAKEUP_USB);
                constexpr auto uart_bit = bit(ESP_SLEEP_WAKEUP_UART);
                constexpr auto named = timer_bit | gpio_bit | bt_bit | usb_bit | uart_bit;
                if (mask & timer_bit) ++totals.timer;
                if (mask & gpio_bit) ++totals.gpio;
                if (mask & bt_bit) ++totals.bluetooth;
                if (mask & usb_bit) ++totals.usb;
                if (mask & uart_bit) ++totals.uart;
                if (mask & ~named) ++totals.other;
                if (mask & (mask - 1)) ++totals.multiple;
            }
        }
        portEXIT_CRITICAL(&mux);
        return ESP_OK;
    }
    // IDF 6.1.1 traverses its callback lists under its PM switch lock, not
    // the registration-list lock. A short-lived NO_LIGHT_SLEEP lock safely
    // excludes auto-sleep while registering/unregistering on Main.
    esp_err_t change_callbacks(bool enable) {
        esp_pm_lock_handle_t control = nullptr;
        auto err = esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "diag_control", &control);
        if (err != ESP_OK) return err;
        err = esp_pm_lock_acquire(control);
        if (err == ESP_OK) {
            esp_pm_sleep_cbs_register_config_t c{};
            c.enter_cb = enter;
            c.exit_cb = exit;
            err = enable ? esp_pm_light_sleep_register_cbs(&c) : esp_pm_light_sleep_unregister_cbs(&c);
            // Registration can partially succeed (entry allocated, exit OOM).
            if (enable && err != ESP_OK) (void)esp_pm_light_sleep_unregister_cbs(&c);
            ESP_ERROR_CHECK(esp_pm_lock_release(control));
        }
        ESP_ERROR_CHECK(esp_pm_lock_delete(control));
        return err;
    }
}

void init() {
    portENTER_CRITICAL(&mux);
    initialized = true;
    portEXIT_CRITICAL(&mux);
}

void loop() {
    portENTER_CRITICAL(&mux);
    const bool enabled = totals.enabled;
    const bool registered = totals.callbacks_registered;
    const bool retry = retry_registration;
    retry_registration = false;
    const bool can_change = totals.last_error == ESP_OK || retry;
    const bool work_needed = enabled || registered;
    portEXIT_CRITICAL(&mux);
    if (!work_needed) return; // Normal firmware: no PMU read or timer call.

    // Cached data only; the hardware layer ran before this pass. The PMU's
    // conservative guard is deliberately not a measurement exclusion by itself.
    const auto p = axp::get_battery_state();
    const bool host = hardware::system::usb_host_connected();
    const bool external_now = host || (p.valid && (p.charger_connected || p.shutdown_power == axp::ShutdownPower::external));
    const bool known_now = p.valid && p.battery_present &&
        (p.shutdown_power == axp::ShutdownPower::battery || p.shutdown_power == axp::ShutdownPower::checking);
    portENTER_CRITICAL(&mux);
    power_known = known_now;
    external = external_now;
    totals.battery_only = known_now && !external_now;
    reconcile_locked();
    portEXIT_CRITICAL(&mux);

    if (enabled != registered && can_change) {
        const auto err = change_callbacks(enabled);
        portENTER_CRITICAL(&mux);
        if (err == ESP_OK) totals.callbacks_registered = enabled;
        totals.last_error = err;
        reconcile_locked();
        portEXIT_CRITICAL(&mux);
    }
}

esp_err_t set_enabled(bool enable) {
    portENTER_CRITICAL(&mux);
    if (!initialized) { portEXIT_CRITICAL(&mux); return ESP_ERR_INVALID_STATE; }
    if (totals.enabled == enable && totals.last_error == ESP_OK) {
        portEXIT_CRITICAL(&mux);
        return ESP_OK;
    }
    totals.enabled = enable;
    totals.last_error = ESP_OK;
    retry_registration = true;
    // Do not start a newly enabled session using a stale power observation.
    if (enable) { totals.battery_only = false; power_known = false; }
    reconcile_locked();
    portEXIT_CRITICAL(&mux);
    scheduler::wake();
    return ESP_OK;
}

esp_err_t reset() {
    portENTER_CRITICAL(&mux);
    if (!initialized) { portEXIT_CRITICAL(&mux); return ESP_ERR_INVALID_STATE; }
    const auto old = totals;
    totals = {};
    totals.enabled = old.enabled;
    totals.callbacks_registered = old.callbacks_registered;
    totals.display_asleep = old.display_asleep;
    totals.battery_only = old.battery_only;
    totals.phase = old.phase;
    totals.last_error = old.last_error;
    entry_recorded = false;
    const auto now = locks::reset();
    if (measuring) {
        window_start = now;
        totals.windows = 1;
    }
    portEXIT_CRITICAL(&mux);
    return ESP_OK;
}

void observe_display(bool asleep) {
    portENTER_CRITICAL(&mux);
    if (totals.display_asleep == asleep) { portEXIT_CRITICAL(&mux); return; }
    totals.display_asleep = asleep;
    reconcile_locked();
    portEXIT_CRITICAL(&mux);
}

Status get_status() {
    portENTER_CRITICAL(&mux);
    Status s = totals;
    s.application_locks = locks::get_snapshot();
    if (measuring) s.measured_us += delta(s.application_locks.sampled_at_us, window_start);
    s.consistent = s.known_sleep_us <= s.measured_us &&
        s.ambiguous_us <= s.measured_us - std::min(s.measured_us, s.known_sleep_us);
    portEXIT_CRITICAL(&mux);
    return s;
}
}
