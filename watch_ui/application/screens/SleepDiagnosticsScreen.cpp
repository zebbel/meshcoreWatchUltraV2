#include "SleepDiagnosticsScreen.h"
#include "SleepDiagnosticsService.h"
#include <cstdio>
#include <cstring>
#include <string>

namespace watch_ui::application {
namespace {
    namespace diag = services::sleep_diagnostics_service;
    constexpr TimerId refresh_timer = 1;
    const char *phase_name(diag::Phase p) {
        switch (p) {
            case diag::Phase::disabled: return "Off (results retained)";
            case diag::Phase::starting: return "Starting";
            case diag::Phase::display_on: return "Paused: display on";
            case diag::Phase::external_power: return "Paused: external power";
            case diag::Phase::power_unknown: return "Paused: power unknown";
            case diag::Phase::measuring: return "Measuring";
            case diag::Phase::fault: return "Error";
        }
        return "Unknown";
    }
    const char *type_name(esp_pm_lock_type_t t) {
        switch (t) {
            case ESP_PM_NO_LIGHT_SLEEP: return "NO SLEEP";
            case ESP_PM_CPU_FREQ_MAX: return "CPU MAX";
            case ESP_PM_APB_FREQ_MAX: return "APB MAX";
            default: return "?";
        }
    }
    void set_text(lv_obj_t *label, const char *s) {
        if (label && std::strcmp(lv_label_get_text(label), s) != 0) lv_label_set_text(label, s);
    }
    unsigned long long ull(uint64_t n) { return static_cast<unsigned long long>(n); }
    double secs(uint64_t us) { return static_cast<double>(us) / 1000000.0; }
}
void SleepDiagnosticsScreen::init() {
    if (widgets_.enable_switch)
        lv_obj_add_event_cb(widgets_.enable_switch, event_cb, LV_EVENT_VALUE_CHANGED, this);
    if (widgets_.reset_button)
        lv_obj_add_event_cb(widgets_.reset_button, event_cb, LV_EVENT_CLICKED, this);
    if (widgets_.refresh_button)
        lv_obj_add_event_cb(widgets_.refresh_button, event_cb, LV_EVENT_CLICKED, this);
}
void SleepDiagnosticsScreen::on_enter() { refresh_with_retry(); }
void SleepDiagnosticsScreen::on_wake() { refresh_with_retry(); }
void SleepDiagnosticsScreen::on_exit() { (void)stop_timer(refresh_timer); retries_ = 0; }
void SleepDiagnosticsScreen::on_sleep() { (void)stop_timer(refresh_timer); retries_ = 0; }
void SleepDiagnosticsScreen::on_timer(TimerId id) {
    if (id == refresh_timer) refresh();
}
void SleepDiagnosticsScreen::event_cb(lv_event_t *event) {
    auto *self = static_cast<SleepDiagnosticsScreen *>(lv_event_get_user_data(event));
    if (!self || self->updating_) return;
    auto *obj = lv_event_get_target_obj(event);
    if (obj == self->widgets_.enable_switch) {
        (void)diag::set_enabled(lv_obj_has_state(obj, LV_STATE_CHECKED));
    } else if (obj == self->widgets_.reset_button) {
        (void)diag::reset();
    } else if (obj == self->widgets_.refresh_button) {
        diag::refresh_locks();
    }
    self->refresh_with_retry();
}
void SleepDiagnosticsScreen::refresh_with_retry() {
    // Bounded one-shots only, dispatched by the existing visible-screen
    // timer manager while the screen is visible. No off-screen UI activity.
    retries_ = 8;
    (void)stop_timer(refresh_timer);
    refresh();
}
void SleepDiagnosticsScreen::refresh() {
    const auto s = diag::get_status();
    const auto list = diag::get_lock_list();
    updating_ = true;
    if (widgets_.enable_switch) {
        if (s.enabled) lv_obj_add_state(widgets_.enable_switch, LV_STATE_CHECKED);
        else lv_obj_remove_state(widgets_.enable_switch, LV_STATE_CHECKED);
    }
    updating_ = false;

    char line[384]{};
    char pct[40] = "N/A";
    if (s.measured_us && s.consistent)
        std::snprintf(pct, sizeof(pct), "%.1f%%", 100.0 * double(s.known_sleep_us) / double(s.measured_us));
    const auto seconds = static_cast<unsigned long long>(s.measured_us / 1000000);
    std::snprintf(line, sizeof(line),
        "%s\nElapsed %02llu:%02llu:%02llu (%u windows)\nKnown sleep calls %s (%.2f s)\n"
        "Wakes %llu  Skips %llu  Ambiguous %llu\nTimer %llu  GPIO %llu  BT %llu\n"
        "USB %llu  UART %llu  Other %llu\nLongest %.1f ms  Min %.1f ms",
        phase_name(s.phase), seconds/3600, seconds/60%60, seconds%60, unsigned(s.windows),
        pct, secs(s.known_sleep_us), ull(s.known_wakes), ull(s.skipped), ull(s.ambiguous),
        ull(s.timer), ull(s.gpio), ull(s.bluetooth), ull(s.usb), ull(s.uart), ull(s.other),
        double(s.longest_sleep_us)/1000.0, double(s.shortest_sleep_us)/1000.0);
    std::string summary(line);
    if (s.last_error != ESP_OK) { summary += "\n"; summary += esp_err_to_name(s.last_error); }
    if (!s.consistent) summary += "\nTiming inconsistent; percentage unavailable";
    std::snprintf(line, sizeof(line), "\nOpportunities %llu  Ambiguous %.2f s\n"
        "Wake bins <10 / <50 / <100 / <500 / 500+ ms:\n%llu / %llu / %llu / %llu / %llu",
        ull(s.opportunities), secs(s.ambiguous_us), ull(s.lt10ms), ull(s.lt50ms), ull(s.lt100ms),
        ull(s.lt500ms), ull(s.ge500ms));
    summary += line;
    set_text(widgets_.summary_label, summary.c_str());

    std::string app;
    std::snprintf(line, sizeof(line), "Project guards (held during measurement)\nNO SLEEP union %.2f s\n", secs(s.application_locks.no_light_sleep_held_us));
    app += line;
    for (const auto &lock : s.application_locks.locks) {
        char held_pct[40] = "N/A";
        if (s.measured_us && lock.held_us <= s.measured_us)
            std::snprintf(held_pct, sizeof(held_pct), "%.1f%%", 100.0 * double(lock.held_us) / double(s.measured_us));
        std::snprintf(line, sizeof(line), "%s [%s]\n  %.2f s (%s) | %llu takes | %u active now\n",
            lock.name, type_name(lock.type), secs(lock.held_us), held_pct, ull(lock.acquisitions), unsigned(lock.active));
        app += line;
    }
    set_text(widgets_.application_locks_label, app.c_str());

    std::string sdk;
    if (list.pending) sdk = "SDK lock sample pending\n";
    else if (!list.revision) sdk = "No SDK sample yet. Enable or refresh.\n";
    if (list.last_error != ESP_OK) { sdk += esp_err_to_name(list.last_error); sdk += "\n"; }
    if (list.truncated) sdk += "List incomplete (limit or concurrent change)\n";
    sdk += list.profiling ? "SDK locks (estimated window time)\n" : "SDK locks (sample counts; timing off)\n";
    if (list.sampled_at_us) {
        std::snprintf(line, sizeof(line), "Sample at %.1f s since boot; counts at sample\n", double(list.sampled_at_us) / 1000000.0);
        sdk += line;
    }
    bool raced = false;
    for (size_t i = 0; i < list.count; ++i) {
        diag::LockRow row{};
        if (!diag::get_lock_row(i, list.revision, row)) { raced = true; break; }
        std::snprintf(line, sizeof(line), "%s [%s] arg %d: %u\n", row.name,
            type_name(row.type), row.arg, row.active);
        sdk += line;
        if (list.profiling) {
            if (row.timing_available) {
                std::snprintf(line, sizeof(line), "  ~%.2f s / %llu takes\n", secs(row.window_held_us), ull(row.window_acquisitions));
                sdk += line;
            } else sdk += "  Time unavailable\n";
        }
    }
    if (raced) sdk = "SDK sample changed; refreshing";
    set_text(widgets_.sdk_locks_label, sdk.c_str());
    if (retries_ && (list.pending || raced || s.phase == diag::Phase::starting ||
                    (!s.enabled && s.callbacks_registered && s.last_error == ESP_OK))) {
        --retries_;
        (void)start_timer(refresh_timer, 150, false, TimerMode::ScreenVisible);
    }
}
}
