#include "SleepDiagnosticsService.h"
#include "AXP2101.h"
#include "System.h"
#include "Scheduler.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "sdkconfig.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

namespace services::sleep_diagnostics_service {
namespace {
    namespace axp = hardware::axp2101;
    namespace locks = power_lock_diagnostics;
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    Status totals{};
    bool initialized = false, measuring = false, power_known = false, external = false;
    bool refresh_pending = false, capture_in_progress = false, retry_registration = false;
    bool entry_recorded = false;
    uint32_t boundary = 0, session = 0;
    int64_t window_start = 0;
    uint32_t sampled_boundary = 0; // Main-only
    uint32_t sampled_session = 0;
    constexpr bool extended =
#if CONFIG_PM_PROFILING
        true;
#else
        false;
#endif

    struct RawRow {
        LockRow row{};
        bool profiled = false;
        uint64_t boot_us = 0, boot_count = 0;
    };
    struct Sample {
        RawRow rows[max_sdk_locks]{};
        size_t count = 0;
        int64_t time = 0;
        bool incomplete = false;
        esp_err_t error = ESP_OK;
    };
    // Only Main writes these scratch samples. No dump from sleep callbacks
    // or WatchUI. The published list is copied under the service lock.
    // Allocate the larger storage lazily in PSRAM; the ordinary disabled
    // firmware retains only small counters/state in internal memory. Keep the
    // storage once requested so results remain readable after disable.
    struct Storage {
        Sample work{};
#if CONFIG_PM_PROFILING
        Sample start_sample{}, finished_sample{};
#endif
        LockRow published_rows[max_sdk_locks]{};
        char dump_buffer[8192]{};
    };
    Storage *storage = nullptr;
#if CONFIG_PM_PROFILING
    uint32_t start_boundary = 0, start_session = 0, finished_session = 0;
    uint32_t completed_windows = 0;
    bool start_valid = false;
#endif
    LockList published{};

    uint64_t delta(int64_t now, int64_t then) {
        return now > then ? static_cast<uint64_t>(now - then) : 0;
    }
    void reconcile_locked() {
        const bool next = totals.enabled && totals.callbacks_registered &&
                         totals.last_error == ESP_OK && totals.display_asleep && totals.battery_only;
        if (next != measuring) {
            entry_recorded = false;
            ++boundary;
            if (next) {
                window_start = locks::begin_window();
                ++totals.windows;
                if (extended) refresh_pending = true;
            } else {
                totals.measured_us += delta(locks::end_window(), window_start);
                refresh_pending = true;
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

    bool parse_row(const char *line, RawRow &out) {
        // IDF 6.1.1 prints a 15-character name field (unnamed: lock@pointer),
        // then a type token, arg and reference count. Names may contain spaces.
        const char *type = nullptr;
        size_t name_len = 0;
        if (std::strncmp(line, "lock@", 5) == 0) {
            type = std::strchr(line, ' ');
            if (!type) return false;
            name_len = static_cast<size_t>(type - line);
        } else {
            if (std::strlen(line) < 16 || line[15] != ' ') return false;
            type = line + 16;
            name_len = 15;
        }
        while (*type == ' ') ++type;
        char type_name[16]{};
        unsigned active = 0, count = 0;
        int arg = 0;
        unsigned long long us = 0;
        const int fields = std::sscanf(type, "%15s %d %u %u %llu", type_name, &arg, &active, &count, &us);
        if (fields < 3) return false;
        if (std::strcmp(type_name, "CPU_FREQ_MAX") == 0) out.row.type = ESP_PM_CPU_FREQ_MAX;
        else if (std::strcmp(type_name, "APB_FREQ_MAX") == 0) out.row.type = ESP_PM_APB_FREQ_MAX;
        else if (std::strcmp(type_name, "NO_LIGHT_SLEEP") == 0) out.row.type = ESP_PM_NO_LIGHT_SLEEP;
        else return false;
        name_len = std::min(name_len, sizeof(out.row.name)-1);
        while (name_len && line[name_len-1] == ' ') --name_len;
        std::memcpy(out.row.name, line, name_len);
        out.row.name[name_len] = '\0';
        out.row.arg = arg;
        out.row.active = active;
        out.profiled = extended && fields == 5;
        out.boot_us = us;
        out.boot_count = count;
        return true;
    }

    void collect_sample(Sample &s) {
        auto &dump_buffer = storage->dump_buffer;
        // Clear only the metadata; each accepted row below is overwritten.
        s.count = 0; s.incomplete = false; s.error = ESP_OK;
        dump_buffer[0] = '\0';
        s.time = esp_timer_get_time();
        FILE *stream = fmemopen(dump_buffer, sizeof(dump_buffer), "w");
        if (!stream) { s.error = ESP_ERR_NO_MEM; return; }
        s.error = esp_pm_dump_locks(stream);
        const bool flush_failed = std::fflush(stream) != 0;
        const bool stream_failed = std::ferror(stream) != 0;
        const bool close_failed = std::fclose(stream) != 0;
        s.incomplete = flush_failed || stream_failed || close_failed;
        dump_buffer[sizeof(dump_buffer)-1] = '\0';
        if (s.error != ESP_OK) return;
        bool header = false;
        for (char *line = dump_buffer; *line;) {
            char *end = std::strchr(line, '\n');
            if (end) *end = '\0';
            if (!header) {
                if (std::strncmp(line, "Name", 4) == 0) header = true;
            } else {
                RawRow row{};
                if (parse_row(line, row)) {
                    if (s.count < max_sdk_locks) s.rows[s.count++] = row;
                    else s.incomplete = true;
                }
            }
            if (!end) break;
            line = end + 1;
        }
        if (!header) { s.error = ESP_FAIL; return; }
        // Detect truncation or unknown/missing row format. The count can
        // legitimately change during the separate SDK calls; mark incomplete
        // rather than claiming that a racing snapshot contains every lock.
        esp_pm_lock_stats_t stats[ESP_PM_LOCK_MAX]{};
        if (esp_pm_get_lock_stats_all(stats) == ESP_OK) {
            size_t created = 0;
            for (const auto &stat : stats) created += stat.created;
            if (created != s.count) s.incomplete = true;
        } else s.incomplete = true;
    }

#if CONFIG_PM_PROFILING
    bool same_key(const LockRow &a, const LockRow &b) {
        return a.type == b.type && a.arg == b.arg && std::strcmp(a.name, b.name) == 0;
    }
    const RawRow *unique(const Sample &sample, const LockRow &key) {
        const RawRow *found = nullptr;
        for (size_t i = 0; i < sample.count; ++i) {
            if (!same_key(sample.rows[i].row, key)) continue;
            if (found) return nullptr; // Names can be truncated/duplicated
            found = &sample.rows[i];
        }
        return found;
    }
    // Main-only. Approximate, because the two SDK dump timestamps are
    // sampled on existing Main passes, not in the exact display hooks.
    void profile_sample(uint32_t sess, uint32_t edge, bool active, uint32_t windows, bool changed) {
        auto &work = storage->work;
        auto &start_sample = storage->start_sample;
        auto &finished_sample = storage->finished_sample;
        if (finished_session != sess) {
            finished_session = sess;
            completed_windows = 0;
            finished_sample.count = 0;
            start_valid = false;
        }
        const bool good = work.error == ESP_OK && !work.incomplete;
        if (active && changed) {
            start_sample = work;
            start_valid = good;
            start_boundary = edge;
            start_session = sess;
        } else if (!active && changed && windows) {
            const bool pair = good && start_valid && start_session == sess &&
                              start_boundary + 1 == edge && completed_windows + 1 == windows;
            for (size_t i = 0; i < work.count; ++i) {
                auto &r = work.rows[i];
                const auto *before = pair ? unique(start_sample, r.row) : nullptr;
                const auto *prior = windows > 1 ? unique(finished_sample, r.row) : nullptr;
                if (!before || !r.profiled || !before->profiled || !unique(work, r.row) ||
                    r.boot_us < before->boot_us || r.boot_count < before->boot_count ||
                    (windows > 1 && (!prior || !prior->row.timing_available))) continue;
                r.row.timing_available = true;
                r.row.window_held_us = r.boot_us - before->boot_us + (prior ? prior->row.window_held_us : 0);
                r.row.window_acquisitions = r.boot_count - before->boot_count + (prior ? prior->row.window_acquisitions : 0);
            }
            completed_windows = windows;
            finished_sample = work;
            start_valid = false;
        } else if (!active && windows && completed_windows == windows) {
            for (size_t i = 0; i < work.count; ++i) {
                auto &r = work.rows[i].row;
                const auto *prior = unique(finished_sample, r);
                if (prior && unique(work, r) && prior->row.timing_available) {
                    r.timing_available = true;
                    r.window_held_us = prior->row.window_held_us;
                    r.window_acquisitions = prior->row.window_acquisitions;
                }
            }
        }
    }
#endif

    void capture_if_requested() {
        portENTER_CRITICAL(&mux);
        const bool requested = refresh_pending;
        refresh_pending = false;
        capture_in_progress = requested;
        const auto edge = boundary, sess = session, windows = totals.windows;
        const bool active = measuring;
        portEXIT_CRITICAL(&mux);
        if (!requested) return;
        if (!storage) {
            void *memory = heap_caps_malloc(sizeof(Storage), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            auto *allocated = memory ? new (memory) Storage{} : nullptr;
            portENTER_CRITICAL(&mux);
            if (allocated) storage = allocated;
            else {
                published.last_error = ESP_ERR_NO_MEM;
                published.sampled_at_us = esp_timer_get_time();
                ++published.revision;
                capture_in_progress = false;
            }
            portEXIT_CRITICAL(&mux);
            if (!allocated) return; // collection of sleep/app-lock counters still works
        }
        auto &work = storage->work;
        collect_sample(work);
        const bool changed = edge != sampled_boundary || sess != sampled_session;
        portENTER_CRITICAL(&mux);
        const bool raced = edge != boundary || sess != session;
        if (raced) { refresh_pending = true; capture_in_progress = false; }
        portEXIT_CRITICAL(&mux);
        if (raced) { scheduler::wake(); return; }
#if CONFIG_PM_PROFILING
        profile_sample(sess, edge, active, windows, changed);
#else
        (void)windows; (void)active; (void)changed;
#endif
        sampled_boundary = edge;
        sampled_session = sess;
        portENTER_CRITICAL(&mux);
        if (edge == boundary && sess == session) {
            published.count = work.count;
            published.sampled_at_us = work.time;
            published.truncated = work.incomplete;
            published.last_error = work.error;
            published.profiling = extended;
            ++published.revision;
            for (size_t i = 0; i < work.count; ++i) storage->published_rows[i] = work.rows[i].row;
        } else refresh_pending = true;
        capture_in_progress = false;
        const bool again = refresh_pending;
        portEXIT_CRITICAL(&mux);
        if (again) scheduler::wake();
    }
}

void init() {
    portENTER_CRITICAL(&mux);
    initialized = true;
    published.profiling = extended;
    portEXIT_CRITICAL(&mux);
}

void loop() {
    portENTER_CRITICAL(&mux);
    const bool enabled = totals.enabled;
    const bool registered = totals.callbacks_registered;
    const bool retry = retry_registration;
    retry_registration = false;
    const bool can_change = totals.last_error == ESP_OK || retry;
    const bool work_needed = enabled || registered || refresh_pending;
    portEXIT_CRITICAL(&mux);
    if (!work_needed) return; // Normal firmware: no PMU read, dump or timer call.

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
    capture_if_requested();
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
    refresh_pending = true;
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
    ++session;
    ++boundary;
    const auto now = locks::reset();
    if (measuring) {
        window_start = now;
        totals.windows = 1;
    }
    // Immediately invalidate the previous SDK timing; refresh on Main.
    for (size_t i = 0; i < published.count; ++i) {
        storage->published_rows[i].timing_available = false;
        storage->published_rows[i].window_held_us = storage->published_rows[i].window_acquisitions = 0;
    }
    ++published.revision;
    refresh_pending = true;
    portEXIT_CRITICAL(&mux);
    scheduler::wake();
    return ESP_OK;
}

void observe_display(bool asleep) {
    portENTER_CRITICAL(&mux);
    if (totals.display_asleep == asleep) { portEXIT_CRITICAL(&mux); return; }
    totals.display_asleep = asleep;
    reconcile_locked();
    const bool wake = refresh_pending && totals.enabled;
    portEXIT_CRITICAL(&mux);
    if (wake) scheduler::wake(); // A boundary only, not a periodic wake.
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

void refresh_locks() {
    portENTER_CRITICAL(&mux);
    const bool ready = initialized;
    if (ready) refresh_pending = true;
    portEXIT_CRITICAL(&mux);
    if (ready) scheduler::wake();
}

LockList get_lock_list() {
    portENTER_CRITICAL(&mux);
    auto s = published;
    s.pending = refresh_pending || capture_in_progress;
    portEXIT_CRITICAL(&mux);
    return s;
}
bool get_lock_row(size_t index, uint32_t revision, LockRow &out) {
    portENTER_CRITICAL(&mux);
    const bool valid = published.revision == revision && index < published.count;
    if (valid) out = storage->published_rows[index];
    portEXIT_CRITICAL(&mux);
    return valid;
}
}
