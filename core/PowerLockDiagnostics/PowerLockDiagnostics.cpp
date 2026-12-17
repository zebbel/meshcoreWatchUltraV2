#include "PowerLockDiagnostics.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

namespace power_lock_diagnostics {
    namespace {
        struct Entry {
            LockTiming timing;
            int64_t since = 0;
        };
        Entry entries[lock_count] = {
            {{"usb_vbus", ESP_PM_NO_LIGHT_SLEEP}},
            {{"gps_uart", ESP_PM_NO_LIGHT_SLEEP}},
            {{"sd-active", ESP_PM_NO_LIGHT_SLEEP}},
            {{"lvgl_render", ESP_PM_CPU_FREQ_MAX}}
        };
        portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
        bool measuring = false;
        uint32_t blockers = 0;
        int64_t blockers_since = 0;
        uint64_t blockers_total = 0;

        uint64_t delta(int64_t now, int64_t start) {
            return now > start ? static_cast<uint64_t>(now - start) : 0;
        }

        // Each handle's SDK operations are already serialized by its owner.
        // Never call a PM function while holding the diagnostic spinlock.
        void record(Id id, bool taking) {
            portENTER_CRITICAL(&mux);
            auto &e = entries[static_cast<size_t>(id)];
            auto &t = e.timing;
            const bool edge = taking ? t.active++ == 0 : (t.active && --t.active == 0);
            if (edge) {
                const auto now = measuring ? esp_timer_get_time() : 0;
                if (taking) {
                    if (measuring) { e.since = now; ++t.acquisitions; }
                    if (t.type == ESP_PM_NO_LIGHT_SLEEP && blockers++ == 0 && measuring)
                        blockers_since = now;
                } else {
                    if (measuring) t.held_us += delta(now, e.since);
                    if (t.type == ESP_PM_NO_LIGHT_SLEEP && blockers && --blockers == 0 && measuring)
                        blockers_total += delta(now, blockers_since);
                }
            }
            portEXIT_CRITICAL(&mux);
        }
    }

    esp_err_t acquire(esp_pm_lock_handle_t handle, Id id) {
        const auto err = esp_pm_lock_acquire(handle);
        if (err == ESP_OK) record(id, true);
        return err;
    }
    esp_err_t release(esp_pm_lock_handle_t handle, Id id) {
        const auto err = esp_pm_lock_release(handle);
        if (err == ESP_OK) record(id, false);
        return err;
    }
    int64_t begin_window() {
        portENTER_CRITICAL(&mux);
        const auto now = esp_timer_get_time();
        if (!measuring) {
            measuring = true;
            for (auto &e : entries) if (e.timing.active) e.since = now;
            if (blockers) blockers_since = now;
        }
        portEXIT_CRITICAL(&mux);
        return now;
    }
    int64_t end_window() {
        portENTER_CRITICAL(&mux);
        const auto now = esp_timer_get_time();
        if (measuring) {
            for (auto &e : entries) if (e.timing.active) e.timing.held_us += delta(now, e.since);
            if (blockers) blockers_total += delta(now, blockers_since);
            measuring = false;
        }
        portEXIT_CRITICAL(&mux);
        return now;
    }
    int64_t reset() {
        portENTER_CRITICAL(&mux);
        const auto now = measuring ? esp_timer_get_time() : 0;
        for (auto &e : entries) {
            e.timing.held_us = e.timing.acquisitions = 0;
            e.since = now;
        }
        blockers_total = 0;
        blockers_since = now;
        portEXIT_CRITICAL(&mux);
        return now;
    }
    Snapshot get_snapshot() {
        portENTER_CRITICAL(&mux);
        const auto now = measuring ? esp_timer_get_time() : 0;
        Snapshot s{};
        s.sampled_at_us = now;
        s.no_light_sleep_held_us = blockers_total;
        if (measuring && blockers) s.no_light_sleep_held_us += delta(now, blockers_since);
        for (size_t i = 0; i < lock_count; ++i) {
            s.locks[i] = entries[i].timing;
            if (measuring && s.locks[i].active) s.locks[i].held_us += delta(now, entries[i].since);
        }
        portEXIT_CRITICAL(&mux);
        return s;
    }
}
