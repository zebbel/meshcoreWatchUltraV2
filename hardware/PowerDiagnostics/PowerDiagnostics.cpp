#include "PowerDiagnostics.h"

#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
#include "BHI260AP.h"
#include "Board.h"
#include "Buttons.h"
#include "Scheduler.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include <algorithm>
#include <cinttypes>

namespace hardware::power_diagnostics {
    namespace {
        constexpr const char *tag = "PowerDiag";
        constexpr uint32_t cause(esp_sleep_wakeup_cause_t source){
            return uint32_t{1} << static_cast<unsigned>(source);
        }
        constexpr uint32_t timer_bit = cause(ESP_SLEEP_WAKEUP_TIMER);
        constexpr uint32_t gpio_bit = cause(ESP_SLEEP_WAKEUP_GPIO);
        constexpr uint32_t bt_bit = cause(ESP_SLEEP_WAKEUP_BT);
        constexpr uint32_t usb_bit = cause(ESP_SLEEP_WAKEUP_USB);
        constexpr uint32_t classified_bits = timer_bit | gpio_bit | bt_bit | usb_bit;

        struct SleepTotals {
            uint64_t known_wakes = 0, skipped = 0, ambiguous = 0;
            uint64_t known_call_us = 0, ambiguous_call_us = 0, longest_call_us = 0;
            uint64_t timer = 0, gpio = 0, bt = 0, usb = 0, other = 0, multiple = 0;
            uint64_t motion_high = 0, radio_high = 0, touch_low = 0, pmu_low = 0,
                     boot_low = 0, no_pin_candidate = 0;
            uint64_t lt10ms = 0, lt50ms = 0, lt100ms = 0, lt500ms = 0, ge500ms = 0;
        };
        // The SDK serializes auto-sleep callbacks with its PM switch lock. The
        // private lock also serializes Main's session boundary with the callback.
        // Never call a PM/RTOS blocking API, logging or a driver service under it.
        portMUX_TYPE sleep_mux = portMUX_INITIALIZER_UNLOCKED;
        SleepTotals sleep_totals{};
        bool recording = false; // Access only under sleep_mux.

        esp_err_t on_sleep_exit(int64_t elapsed_us, void *){
            portENTER_CRITICAL(&sleep_mux);
            if(!recording){
                portEXIT_CRITICAL(&sleep_mux);
                return ESP_OK;
            }
            // IDF 6.1.1 also calls the exit hook with zero when it skips the
            // sleep call, and with a positive duration for rejected attempts.
            if(elapsed_us <= 0){
                ++sleep_totals.skipped;
                portEXIT_CRITICAL(&sleep_mux);
                return ESP_OK;
            }
            const auto duration = static_cast<uint64_t>(elapsed_us);
            // Public API returns UNDEFINED for a rejected sleep (and may do
            // so for an unclassified wake). Never count that as a known wake.
            const uint32_t mask = esp_sleep_get_wakeup_causes() & ~cause(ESP_SLEEP_WAKEUP_UNDEFINED);
            if(mask == 0){
                ++sleep_totals.ambiguous;
                sleep_totals.ambiguous_call_us += duration;
                portEXIT_CRITICAL(&sleep_mux);
                return ESP_OK;
            }
            ++sleep_totals.known_wakes;
            sleep_totals.known_call_us += duration;
            sleep_totals.longest_call_us = std::max(sleep_totals.longest_call_us, duration);
            if(duration < 10000) ++sleep_totals.lt10ms;
            else if(duration < 50000) ++sleep_totals.lt50ms;
            else if(duration < 100000) ++sleep_totals.lt100ms;
            else if(duration < 500000) ++sleep_totals.lt500ms;
            else ++sleep_totals.ge500ms;
            if(mask & timer_bit) ++sleep_totals.timer;
            if(mask & bt_bit) ++sleep_totals.bt;
            if(mask & usb_bit) ++sleep_totals.usb;
            if(mask & ~classified_bits) ++sleep_totals.other;
            if(mask & (mask - 1)) ++sleep_totals.multiple;
            if(mask & gpio_bit){
                ++sleep_totals.gpio;
                // GPIO wake is grouped on S3. Read existing input levels once
                // after the sleep call. These are candidates, not attribution;
                // BOOT releases (high) and pulses may have no low candidate.
                const bool motion = gpio_get_level(board::pins::motion_irq) != 0;
                const bool radio = gpio_get_level(board::pins::lora_dio1) != 0;
                const bool touch = gpio_get_level(board::pins::touch_irq) == 0;
                const bool pmu = gpio_get_level(board::pins::pmu_irq) == 0;
                const bool boot = gpio_get_level(board::pins::boot_button) == 0;
                if(motion) ++sleep_totals.motion_high;
                if(radio) ++sleep_totals.radio_high;
                if(touch) ++sleep_totals.touch_low;
                if(pmu) ++sleep_totals.pmu_low;
                if(boot) ++sleep_totals.boot_low;
                if(!motion && !radio && !touch && !pmu && !boot) ++sleep_totals.no_pin_candidate;
            }
            portEXIT_CRITICAL(&sleep_mux);
            return ESP_OK;
        }

        struct Report {
            uint32_t id = 0, segments = 0, invalid_interruptions = 0;
            uint64_t window_us = 0, guard_held_us = 0;
            uint32_t guard_transitions = 0;
            SleepTotals sleep{};
            scheduler::WakeDiagnostics main{};
            bhi260ap::FifoDiagnostics fifo{};
            uint64_t steps_delta = 0;
            uint32_t steps_known_segments = 0, steps_unknown_segments = 0;
            uint32_t generation_first = 0, generation_last = 0;
            bhi260ap::FeatureMask features_first = 0, features_last = 0;
            bhi260ap::State state_first = bhi260ap::State::uninitialized;
            bhi260ap::State state_last = bhi260ap::State::uninitialized;
        };
        // Main-only state, independent of the PM callback except sleep_totals.
        bool available = false, window_open = false, segment_open = false;
        bool replay_available = false;
        uint32_t next_id = 0, replay_boot_sequence = 0;
        Report report{};
        int64_t segment_start_us = 0, guard_since_us = 0;
        bool segment_guard_held = false;
        scheduler::WakeDiagnostics main_start{};
        bhi260ap::FifoDiagnostics fifo_start{};
        bhi260ap::Status motion_start{};

        template<class T>
        void add_delta(T &total, const T &before, const T &after, uint32_t T::*field){
            // All source counters are unsigned boot-local modulo-2^32.
            total.*field += static_cast<uint32_t>(after.*field - before.*field);
        }
        void accumulate_main(const scheduler::WakeDiagnostics &end){
            using S = scheduler::WakeDiagnostics;
            constexpr uint32_t S::*fields[] = {
                &S::task_wakes, &S::isr_wakes, &S::task_coalesced, &S::isr_coalesced,
                &S::deadline_requests, &S::passes, &S::indefinite_waits, &S::timed_waits,
                &S::signaled, &S::timed_out, &S::pending_work, &S::due_deadline, &S::late_deadline
            };
            for(auto field : fields) add_delta(report.main, main_start, end, field);
        }
        void accumulate_fifo(const bhi260ap::FifoDiagnostics &end){
            using S = bhi260ap::FifoDiagnostics;
            constexpr uint32_t S::*fields[] = {
                &S::irq_callbacks, &S::drain_calls, &S::drain_failures,
                &S::wake_callbacks, &S::nonwake_callbacks, &S::status_callbacks, &S::other_callbacks,
                &S::wake_only_drains, &S::nonwake_only_drains, &S::mixed_drains,
                &S::other_or_empty_drains, &S::wrist_reports, &S::step_reports
            };
            for(auto field : fields) add_delta(report.fifo, fifo_start, end, field);
        }
        void begin_segment(bool guard_held){
            if(!window_open){
                report = {};
                report.id = ++next_id;
                window_open = true;
                replay_available = false;
                portENTER_CRITICAL(&sleep_mux);
                sleep_totals = {};
                portEXIT_CRITICAL(&sleep_mux);
            }
            main_start = scheduler::get_diagnostics();
            fifo_start = bhi260ap::get_fifo_diagnostics();
            motion_start = bhi260ap::get_status();
            if(report.segments == 0){
                report.generation_first = motion_start.generation;
                report.features_first = motion_start.active;
                report.state_first = motion_start.state;
            }
            ++report.segments;
            segment_start_us = esp_timer_get_time();
            guard_since_us = segment_start_us;
            segment_guard_held = guard_held;
            segment_open = true;
            portENTER_CRITICAL(&sleep_mux);
            recording = true;
            portEXIT_CRITICAL(&sleep_mux);
        }
        void account_guard_until(int64_t now){
            if(segment_guard_held && now > guard_since_us)
                report.guard_held_us += static_cast<uint64_t>(now - guard_since_us);
            guard_since_us = now;
        }
        void observe_guard(bool guard_held){
            if(guard_held == segment_guard_held) return;
            account_guard_until(esp_timer_get_time());
            segment_guard_held = guard_held;
            ++report.guard_transitions;
        }
        void end_segment(){
            if(!segment_open) return;
            const int64_t end_us = esp_timer_get_time();
            portENTER_CRITICAL(&sleep_mux);
            recording = false;
            report.sleep = sleep_totals;
            portEXIT_CRITICAL(&sleep_mux);
            account_guard_until(end_us);
            if(end_us > segment_start_us) report.window_us += static_cast<uint64_t>(end_us - segment_start_us);
            accumulate_main(scheduler::get_diagnostics());
            accumulate_fifo(bhi260ap::get_fifo_diagnostics());
            const auto motion_end = bhi260ap::get_status();
            report.generation_last = motion_end.generation;
            report.features_last = motion_end.active;
            report.state_last = motion_end.state;
            if(motion_start.steps_valid && motion_end.steps_valid &&
               motion_start.generation == motion_end.generation &&
               motion_start.step_epoch == motion_end.step_epoch &&
               motion_end.steps >= motion_start.steps){
                report.steps_delta += motion_end.steps - motion_start.steps;
                ++report.steps_known_segments;
            }else ++report.steps_unknown_segments;
            segment_open = false;
        }
        void print_report(bool replay){
            const auto &s = report.sleep;
            const auto &m = report.main;
            const auto &f = report.fifo;
            const uint64_t confirmed = report.window_us - std::min(report.window_us, report.guard_held_us);
            const bool consistent = s.known_call_us <= report.window_us && report.guard_held_us <= report.window_us;
            const uint64_t outside = report.window_us - std::min(report.window_us, s.known_call_us);
            const double pct = report.window_us ? 100.0 * static_cast<double>(s.known_call_us) / report.window_us : 0.0;
            const double hz = report.window_us ? 1000000.0 * static_cast<double>(s.known_wakes) / report.window_us : 0.0;
            ESP_LOGI(tag, "session=%" PRIu32 " replay=%u segments=%" PRIu32 " invalid_interruptions=%" PRIu32 " window_us=%" PRIu64,
                     report.id, static_cast<unsigned>(replay), report.segments, report.invalid_interruptions, report.window_us);
            ESP_LOGI(tag, "power: guard_held_us=%" PRIu64 " battery_confirmed_us=%" PRIu64 " guard_transitions=%" PRIu32,
                     report.guard_held_us, confirmed, report.guard_transitions);
            ESP_LOGI(tag, "sleep: known_wakes=%" PRIu64 " known_wake_hz=%.2f skipped=%" PRIu64 " ambiguous=%" PRIu64
                     " known_call_us=%" PRIu64 " ambiguous_call_us=%" PRIu64 " outside_known_call_us=%" PRIu64
                     " known_call_pct=%.2f consistent=%u",
                     s.known_wakes, hz, s.skipped, s.ambiguous, s.known_call_us, s.ambiguous_call_us,
                     outside, pct, static_cast<unsigned>(consistent));
            ESP_LOGI(tag, "causes: timer=%" PRIu64 " gpio=%" PRIu64 " bt=%" PRIu64 " usb=%" PRIu64
                     " other=%" PRIu64 " multiple=%" PRIu64,
                     s.timer, s.gpio, s.bt, s.usb, s.other, s.multiple);
            ESP_LOGI(tag, "gpio_candidates: motion_high=%" PRIu64 " radio_high=%" PRIu64 " touch_low=%" PRIu64
                     " pmu_low=%" PRIu64 " boot_low=%" PRIu64 " none=%" PRIu64,
                     s.motion_high, s.radio_high, s.touch_low, s.pmu_low, s.boot_low, s.no_pin_candidate);
            ESP_LOGI(tag, "sleep_call_histogram: lt10ms=%" PRIu64 " 10to49ms=%" PRIu64 " 50to99ms=%" PRIu64
                     " 100to499ms=%" PRIu64 " ge500ms=%" PRIu64 " longest_us=%" PRIu64,
                     s.lt10ms, s.lt50ms, s.lt100ms, s.lt500ms, s.ge500ms, s.longest_call_us);
            ESP_LOGI(tag, "main: passes=%" PRIu32 " task_wakes=%" PRIu32 " task_coalesced=%" PRIu32
                     " isr_wakes=%" PRIu32 " isr_coalesced=%" PRIu32 " deadline_requests=%" PRIu32,
                     m.passes, m.task_wakes, m.task_coalesced, m.isr_wakes, m.isr_coalesced, m.deadline_requests);
            ESP_LOGI(tag, "main_wait: indefinite=%" PRIu32 " timed=%" PRIu32 " signaled=%" PRIu32
                     " timed_out=%" PRIu32 " pending_work=%" PRIu32 " due=%" PRIu32 " late=%" PRIu32,
                     m.indefinite_waits, m.timed_waits, m.signaled, m.timed_out, m.pending_work, m.due_deadline, m.late_deadline);
            ESP_LOGI(tag, "motion_fifo: irq_callbacks=%" PRIu32 " drains=%" PRIu32 " failed=%" PRIu32
                     " wake_callbacks=%" PRIu32 " nonwake_callbacks=%" PRIu32 " status_callbacks=%" PRIu32 " other_callbacks=%" PRIu32,
                     f.irq_callbacks, f.drain_calls, f.drain_failures, f.wake_callbacks, f.nonwake_callbacks,
                     f.status_callbacks, f.other_callbacks);
            ESP_LOGI(tag, "motion_drains: wake_only=%" PRIu32 " nonwake_only=%" PRIu32 " mixed=%" PRIu32
                     " other_or_empty=%" PRIu32 " wrist_reports=%" PRIu32 " step_reports=%" PRIu32,
                     f.wake_only_drains, f.nonwake_only_drains, f.mixed_drains, f.other_or_empty_drains, f.wrist_reports, f.step_reports);
            ESP_LOGI(tag, "motion_state: state=%u->%u generation=%" PRIu32 "->%" PRIu32 " features=0x%02x->0x%02x"
                     " steps_delta=%" PRIu64 " steps_known_segments=%" PRIu32 " steps_unknown_segments=%" PRIu32,
                     static_cast<unsigned>(report.state_first), static_cast<unsigned>(report.state_last),
                     report.generation_first, report.generation_last, static_cast<unsigned>(report.features_first),
                     static_cast<unsigned>(report.features_last), report.steps_delta,
                     report.steps_known_segments, report.steps_unknown_segments);
            ESP_LOGI(tag, "session=%" PRIu32 " end", report.id);
        }
    }

    void init(){
        if(available) return;
        esp_pm_sleep_cbs_register_config_t config{};
        config.exit_cb = on_sleep_exit;
        const auto err = esp_pm_light_sleep_register_cbs(&config);
        if(err != ESP_OK){
            ESP_LOGW(tag, "Sleep diagnostics unavailable: %s; normal PM unchanged", esp_err_to_name(err));
            return;
        }
        available = true;
        ESP_LOGI(tag, "Battery-session diagnostics ready (revised); unplug USB to measure, reconnect to report; BOOT repeats report or shows status");
    }

    void observe_power(bool valid, bool charger_connected, bool external_power_possible){
        if(!available) return;
        if(valid && !charger_connected){
            if(!segment_open) begin_segment(external_power_possible);
            else observe_guard(external_power_possible);
            return; // No per-pass polling, formatting or extra hardware reads.
        }
        if(!valid){
            if(segment_open){
                end_segment();
                ++report.invalid_interruptions;
            }
            return; // Keep accumulated segments, resume only on a valid sample.
        }
        // Normal charger indication returned. The existing safety policy has
        // already run independently of this diagnostic session.
        if(window_open){
            end_segment();
            window_open = false;
            replay_boot_sequence = buttons::get_status().boot.press_sequence;
            replay_available = true;
            print_report(false);
        }else{
            const auto sequence = buttons::get_status().boot.press_sequence;
            if(sequence == replay_boot_sequence) return;
            replay_boot_sequence = sequence;
            // Every distinct connected BOOT press can replay. USB may have
            // missed earlier prints; do not consume the saved report.
            if(replay_available) print_report(true);
            else ESP_LOGI(tag, "No completed measurement; valid=1 charger_connected=1 external_power_possible=%u; unplug USB after startup and reconnect without reset",
                          static_cast<unsigned>(external_power_possible));
        }
    }
}
#endif
