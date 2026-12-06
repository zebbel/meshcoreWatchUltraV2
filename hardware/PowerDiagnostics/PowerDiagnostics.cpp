#include "PowerDiagnostics.h"

#if defined(CONFIG_MESHCORE_POWER_DIAGNOSTICS) && CONFIG_MESHCORE_POWER_DIAGNOSTICS
#include "BHI260AP.h"
#include "AXP2101.h"
#include "BluetoothTiming.h"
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
#include <cstdio>
#include "SleepOpportunity.h"

// Deliberate A/B experiment. The SDK's visible integer is saved in sdkconfig;
// sdkconfig.defaults alone cannot override it in an existing checkout.
#if CONFIG_FREERTOS_HZ != 100
#error "Stage 9.2 A/B requires CONFIG_FREERTOS_HZ=100 (see docs/hardware/PowerDiagnostics.md)"
#endif
#if CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP != CONFIG_MESHCORE_POWER_TEST_IDLE_TICKS
#error "Stage 9.2 A/B: set CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP in sdkconfig to the test value in sdkconfig.defaults (3=A, 2=B), then build normally"
#endif

#if defined(CONFIG_MESHCORE_POWER_SDK_PROFILING) && CONFIG_MESHCORE_POWER_SDK_PROFILING
#if !CONFIG_PM_PROFILING || !CONFIG_ESP_TIMER_PROFILING
#error "Stage 9.2 SDK profiling selected but SDK options missing; run idf.py reconfigure"
#endif
#endif

// Check the actual SDK flags, not merely the repository selector. Kconfig
// selects these at ordinary configure time; the guard catches inconsistent
// generated configuration without changing runtime PM policy.
#if defined(CONFIG_MESHCORE_PM_FAST_PATH) && CONFIG_MESHCORE_PM_FAST_PATH
#if !CONFIG_PM_SLP_IRAM_OPT || !CONFIG_PM_RTOS_IDLE_OPT || !CONFIG_ESP_TIMER_IN_IRAM
#error "Stage 9.4 PM fast path: SDK IRAM options missing; run idf.py reconfigure"
#endif
#endif

namespace hardware::power_diagnostics {
    namespace {
#if defined(CONFIG_MESHCORE_PM_FAST_PATH) && CONFIG_MESHCORE_PM_FAST_PATH
        constexpr unsigned fast_path_selected = 1;
#else
        constexpr unsigned fast_path_selected = 0;
#endif
#if defined(CONFIG_PM_SLP_IRAM_OPT) && CONFIG_PM_SLP_IRAM_OPT
        constexpr unsigned sleep_iram = 1;
#else
        constexpr unsigned sleep_iram = 0;
#endif
#if defined(CONFIG_PM_RTOS_IDLE_OPT) && CONFIG_PM_RTOS_IDLE_OPT
        constexpr unsigned idle_iram = 1;
#else
        constexpr unsigned idle_iram = 0;
#endif
#if defined(CONFIG_ESP_TIMER_IN_IRAM) && CONFIG_ESP_TIMER_IN_IRAM
        constexpr unsigned timer_iram = 1;
#else
        constexpr unsigned timer_iram = 0;
#endif
        void log_cpu_config(){
            ESP_LOGI("PowerDiag", "cpu_config: stage=9.4 fast_path=%u sleep_iram=%u idle_iram=%u timer_iram=%u",
                fast_path_selected, sleep_iram, idle_iram, timer_iram);
        }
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
            detail::SleepOpportunity opportunities{};
        };
        // The SDK serializes auto-sleep callbacks with its PM switch lock. The
        // private lock also serializes Main's session boundary with the callback.
        // Never call a PM/RTOS blocking API, logging or a driver service under it.
        portMUX_TYPE sleep_mux = portMUX_INITIALIZER_UNLOCKED;
        SleepTotals sleep_totals{};
        bool recording = false; // Access only under sleep_mux.

        esp_err_t on_sleep_enter(int64_t expected_us, void *){
            portENTER_CRITICAL(&sleep_mux);
            if(recording) sleep_totals.opportunities.enter(expected_us);
            portEXIT_CRITICAL(&sleep_mux);
            return ESP_OK;
        }

        esp_err_t on_sleep_exit(int64_t elapsed_us, void *){
            portENTER_CRITICAL(&sleep_mux);
            if(!recording){
                portEXIT_CRITICAL(&sleep_mux);
                return ESP_OK;
            }
            sleep_totals.opportunities.exit(elapsed_us);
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
            axp2101::BatteryState pmu_first{}, pmu_last{}, pmu_reconnect{};
            bluetooth::TimingDiagnostics ble_first{}, ble_last{};
            uint32_t ble_requests=0, ble_submit_failures=0, ble_updates=0, ble_update_failures=0, ble_changes=0, ble_disconnects=0;
            bool ble_stable=true;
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
        bluetooth::TimingDiagnostics ble_start{};
        scheduler::WakeDiagnostics main_start{};
        bhi260ap::FifoDiagnostics fifo_start{};
        bhi260ap::Status motion_start{};

        template<class T>
        void add_delta(T &total, const T &before, const T &after, uint32_t T::*field){
            // All source counters are unsigned boot-local modulo-2^32.
            total.*field += static_cast<uint32_t>(after.*field - before.*field);
        }
        void accumulate_main(Report &target, const scheduler::WakeDiagnostics &end){
            using S = scheduler::WakeDiagnostics;
            constexpr uint32_t S::*fields[] = {
                &S::task_wakes, &S::isr_wakes, &S::task_coalesced, &S::isr_coalesced,
                &S::deadline_requests, &S::passes, &S::indefinite_waits, &S::timed_waits,
                &S::signaled, &S::timed_out, &S::pending_work, &S::due_deadline, &S::late_deadline
            };
            for(auto field : fields) add_delta(target.main, main_start, end, field);
        }
        void accumulate_fifo(Report &target, const bhi260ap::FifoDiagnostics &end){
            using S = bhi260ap::FifoDiagnostics;
            constexpr uint32_t S::*fields[] = {
                &S::irq_callbacks, &S::drain_calls, &S::drain_failures,
                &S::wake_callbacks, &S::nonwake_callbacks, &S::status_callbacks, &S::other_callbacks,
                &S::wake_only_drains, &S::nonwake_only_drains, &S::mixed_drains,
                &S::other_or_empty_drains, &S::wrist_reports, &S::step_reports
            };
            for(auto field : fields) add_delta(target.fifo, fifo_start, end, field);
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
            ble_start = bluetooth::get_timing_diagnostics();
            main_start = scheduler::get_diagnostics();
            fifo_start = bhi260ap::get_fifo_diagnostics();
            motion_start = bhi260ap::get_status();
            if(report.segments == 0){
                report.ble_first = ble_start;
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
        // A live report must not stop/reset the battery session or modify its
        // counters. Main owns Report, so capture into a copy for a BOOT request.
        void capture_segment(Report &target, bool finish){
            if(!segment_open) return;
            const int64_t end_us = esp_timer_get_time();
            portENTER_CRITICAL(&sleep_mux);
            if(finish) recording = false;
            target.sleep = sleep_totals;
            portEXIT_CRITICAL(&sleep_mux);
            if(segment_guard_held && end_us > guard_since_us)
                target.guard_held_us += static_cast<uint64_t>(end_us - guard_since_us);
            if(end_us > segment_start_us) target.window_us += static_cast<uint64_t>(end_us - segment_start_us);
            target.ble_last = bluetooth::get_timing_diagnostics();
            if(ble_start.available && target.ble_last.available){
                // Unsigned subtraction supports the existing modulo-2^32 counters.
                target.ble_requests += target.ble_last.requests - ble_start.requests;
                target.ble_submit_failures += target.ble_last.submit_failures - ble_start.submit_failures;
                target.ble_updates += target.ble_last.updates - ble_start.updates;
                target.ble_update_failures += target.ble_last.update_failures - ble_start.update_failures;
                target.ble_changes += target.ble_last.change_sequence - ble_start.change_sequence;
                target.ble_disconnects += target.ble_last.disconnects - ble_start.disconnects;
            }
            target.ble_stable = target.ble_stable && target.segments==1 && bluetooth::same_timing(ble_start,target.ble_last);
            accumulate_main(target, scheduler::get_diagnostics());
            accumulate_fifo(target, bhi260ap::get_fifo_diagnostics());
            const auto motion_end = bhi260ap::get_status();
            target.generation_last = motion_end.generation;
            target.features_last = motion_end.active;
            target.state_last = motion_end.state;
            if(motion_start.steps_valid && motion_end.steps_valid &&
               motion_start.generation == motion_end.generation &&
               motion_start.step_epoch == motion_end.step_epoch &&
               motion_end.steps >= motion_start.steps){
                target.steps_delta += motion_end.steps - motion_start.steps;
                ++target.steps_known_segments;
            }else ++target.steps_unknown_segments;
            if(finish) segment_open = false;
        }
        void end_segment(){ capture_segment(report, true); }
        void print_report(const Report &report, bool replay, bool live = false){
            const auto &s = report.sleep;
            const auto &m = report.main;
            const auto &f = report.fifo;
            const uint64_t confirmed = report.window_us - std::min(report.window_us, report.guard_held_us);
            const bool consistent = s.known_call_us <= report.window_us && report.guard_held_us <= report.window_us;
            const uint64_t outside = report.window_us - std::min(report.window_us, s.known_call_us);
            const double pct = report.window_us ? 100.0 * static_cast<double>(s.known_call_us) / report.window_us : 0.0;
            const double hz = report.window_us ? 1000000.0 * static_cast<double>(s.known_wakes) / report.window_us : 0.0;
            ESP_LOGI(tag, "session=%" PRIu32 " replay=%u live=%u segments=%" PRIu32 " invalid_interruptions=%" PRIu32 " window_us=%" PRIu64,
                     report.id, static_cast<unsigned>(replay), static_cast<unsigned>(live), report.segments, report.invalid_interruptions, report.window_us);
            ESP_LOGI(tag, "power: guard_held_us=%" PRIu64 " battery_confirmed_us=%" PRIu64 " guard_transitions=%" PRIu32,
                     report.guard_held_us, confirmed, report.guard_transitions);
            const auto print_pmu = [](const char *where, const axp2101::BatteryState &p){
                ESP_LOGI(tag, "pmu_%s: valid=%u raw00=0x%02x raw01=0x%02x vbus_mv=%u adc_valid=%u sleep_guard=%u shutdown_external_possible=%u",
                    where, unsigned(p.valid), unsigned(p.raw_status0), unsigned(p.raw_status1), unsigned(p.vbus_mv),
                    unsigned(p.vbus_valid), unsigned(p.sleep_guard_required), unsigned(p.external_power_possible));
            };
            print_pmu("first", report.pmu_first);
            print_pmu("last", report.pmu_last);
            print_pmu("reconnect", report.pmu_reconnect);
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
            const auto &h = s.opportunities;
            // Bins: <=0, <1ms, <5ms, <10ms, <20ms, <30ms, exactly 30ms,
            // 30-31ms exclusive of 30, >=31ms. IDF subtracts callback overhead.
            ESP_LOGI(tag, "expected_sleep: nonpositive=%" PRIu64 " lt1ms=%" PRIu64
                     " 1to4ms=%" PRIu64 " 5to9ms=%" PRIu64 " 10to19ms=%" PRIu64
                     " 20to29ms=%" PRIu64 " eq30ms=%" PRIu64 " gt30lt31ms=%" PRIu64 " ge31ms=%" PRIu64,
                     h.expected[0], h.expected[1], h.expected[2], h.expected[3], h.expected[4],
                     h.expected[5], h.expected[6], h.expected[7], h.expected[8]);
            ESP_LOGI(tag, "expected_skipped: nonpositive=%" PRIu64 " lt1ms=%" PRIu64
                     " 1to4ms=%" PRIu64 " 5to9ms=%" PRIu64 " 10to19ms=%" PRIu64
                     " 20to29ms=%" PRIu64 " eq30ms=%" PRIu64 " gt30lt31ms=%" PRIu64 " ge31ms=%" PRIu64,
                     h.skipped[0], h.skipped[1], h.skipped[2], h.skipped[3], h.skipped[4],
                     h.skipped[5], h.skipped[6], h.skipped[7], h.skipped[8]);
            ESP_LOGI(tag, "expected_20ms_boundary: eq20ms=%" PRIu64 " gt20lt21ms=%" PRIu64 " skipped_eq20ms=%" PRIu64 " skipped_gt20lt21ms=%" PRIu64,
                     h.exact20, h.near20, h.skipped_exact20, h.skipped_near20);
            ESP_LOGI(tag, "test_config: tick_hz=%u idle_ticks=%u min_idle_us=%u",
                     unsigned(CONFIG_FREERTOS_HZ), unsigned(CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP),
                     unsigned(CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP * (1000000 / CONFIG_FREERTOS_HZ)));
            log_cpu_config();
            const auto print_ble = [](const char *where,const bluetooth::TimingDiagnostics &b){
                ESP_LOGI(tag, "ble_%s: available=%u experiment=%s state=%u ready=%u generation=%" PRIu32
                         " params_valid=%u interval_us=%" PRIu32 " latency=%u supervision_ms=%" PRIu32
                         " adv_min_us=%" PRIu32 " adv_max_us=%" PRIu32 " attempted=%u awaiting_update=%u request_from_us=%" PRIu32
                         " submit_rc=%d last_update_rc=%d requests_boot=%" PRIu32 " submit_failures_boot=%" PRIu32
                         " updates_boot=%" PRIu32 " update_failures_boot=%" PRIu32 " disconnects_boot=%" PRIu32 " last_disconnect_reason=%d",
                    where,unsigned(b.available),b.interval_experiment?"B":"A",unsigned(b.state),unsigned(b.transport_ready),b.connection_generation,
                    unsigned(b.parameters_valid),uint32_t(b.interval)*1250U,unsigned(b.latency),uint32_t(b.supervision)*10U,
                    uint32_t(b.adv_min)*625U,uint32_t(b.adv_max)*625U,unsigned(b.request_attempted),unsigned(b.awaiting_update),uint32_t(b.request_from_interval)*1250U,
                    b.last_submit_rc,b.last_update_rc,b.requests,b.submit_failures,b.updates,b.update_failures,b.disconnects,b.last_disconnect_reason);
            };
            print_ble("first",report.ble_first);
            print_ble("last",report.ble_last);
            ESP_LOGI(tag,"ble_window: stable=%u changes=%" PRIu32 " requests=%" PRIu32 " submit_failures=%" PRIu32
                     " updates=%" PRIu32 " update_failures=%" PRIu32 " disconnects=%" PRIu32 " (state: 0=off 1=starting 2=idle 3=advertising 4=connected 5=authenticated 6=stopping 7=fault)",
                    unsigned(report.ble_stable),report.ble_changes,report.ble_requests,report.ble_submit_failures,report.ble_updates,report.ble_update_failures,report.ble_disconnects);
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
        void print_current_pmu(const axp2101::BatteryState &p){
            const auto d = axp2101::get_power_diagnostics();
            ESP_LOGI(tag, "pmu_now: valid=%u charger=%u charging=%u raw00=0x%02x raw01=0x%02x vbus_mv=%u adc_valid=%u guard=%u shutdown_external_possible=%u",
                unsigned(p.valid), unsigned(p.charger_connected), unsigned(p.charging), unsigned(p.raw_status0),
                unsigned(p.raw_status1), unsigned(p.vbus_mv), unsigned(p.vbus_valid),
                unsigned(p.sleep_guard_required), unsigned(p.external_power_possible));
            ESP_LOGI(tag, "pmu_irq: callbacks=%" PRIu32 " services=%" PRIu32 " failures=%" PRIu32 " rearms=%" PRIu32
                " insert=%" PRIu32 " remove=%" PRIu32 " flags_valid=%u raw48=0x%02x raw49=0x%02x raw4a=0x%02x gpio7_high=%u armed=%u pending=%u retry=%u",
                d.irq_callbacks, d.irq_services, d.irq_failures, d.rearms, d.vbus_insert, d.vbus_remove,
                unsigned(d.irq_flags_valid), unsigned(d.raw48), unsigned(d.raw49), unsigned(d.raw4a),
                unsigned(d.gpio7_high), unsigned(d.irq_armed), unsigned(d.irq_pending), unsigned(d.irq_retry));
            ESP_LOGI(tag, "pmu_last_vbus_irq: raw48=0x%02x raw49=0x%02x raw4a=0x%02x observed_us=%" PRId64,
                unsigned(d.last_vbus48), unsigned(d.last_vbus49), unsigned(d.last_vbus4a), d.last_vbus_irq_us);
            ESP_LOGI(tag, "pmu_refresh: startup=%" PRIu32 " irq=%" PRIu32 " usb=%" PRIu32 " scheduled=%" PRIu32 " settle=%" PRIu32
                " last_reason=%u host_changes=%" PRIu32 " host_last_edge=%u match_known=%u host_edge_us=%" PRId64 " host_match_latency_us=%" PRId64,
                d.samples_startup, d.samples_irq, d.samples_usb, d.samples_scheduled, d.samples_settle,
                unsigned(d.last_sample_reason), d.host_changes, unsigned(d.host_connected), unsigned(d.host_match_known),
                d.host_edge_us, d.host_match_latency_us);
            ESP_LOGI(tag, "pmu_vbus_evidence: state=%u host_known=%u host_connected=%u (0=unknown 1=removal_pending 2=removed 3=inserted 4=ambiguous 5=cold_battery)",
                unsigned(d.vbus_evidence), unsigned(d.host_known), unsigned(d.host_connected));
        }
        void print_sdk_profiles(){
#if defined(CONFIG_MESHCORE_POWER_SDK_PROFILING) && CONFIG_MESHCORE_POWER_SDK_PROFILING
            ESP_LOGI(tag, "SDK profiles begin (boot cumulative, current timers; BOOT request only)");
            auto err = esp_pm_dump_locks(stdout);
            if(err != ESP_OK) ESP_LOGW(tag, "PM lock dump: %s", esp_err_to_name(err));
            err = esp_timer_dump(stdout);
            if(err != ESP_OK) ESP_LOGW(tag, "Timer dump: %s", esp_err_to_name(err));
            fflush(stdout);
            ESP_LOGI(tag, "SDK profiles end");
#else
            ESP_LOGI(tag, "SDK profiling disabled in repository configuration");
#endif
        }
    }

    void init(){
        if(available) return;
        esp_pm_sleep_cbs_register_config_t config{};
        config.enter_cb = on_sleep_enter;
        config.exit_cb = on_sleep_exit;
        const auto err = esp_pm_light_sleep_register_cbs(&config);
        if(err != ESP_OK){
            ESP_LOGW(tag, "Sleep diagnostics unavailable: %s; normal PM unchanged", esp_err_to_name(err));
            return;
        }
        available = true;
        const auto ble = bluetooth::get_timing_diagnostics();
        ESP_LOGI(tag, "Battery-session diagnostics ready (9.4 SDK PM fast path, 9.3.1 BLE test %s, 9.2 revision 7 safety); tick_hz=%u idle_ticks=%u min_idle_us=%u; connected BOOT prints PMU history and SDK profiles",
            ble.interval_experiment ? "B" : "A", unsigned(CONFIG_FREERTOS_HZ),
            unsigned(CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP), unsigned(CONFIG_FREERTOS_IDLE_TIME_BEFORE_SLEEP * (1000000 / CONFIG_FREERTOS_HZ)));
        log_cpu_config();
    }

    void observe_power(const axp2101::BatteryState &power, bool usb_host_connected){
        const bool valid = power.valid, charger_connected = power.charger_connected;
        const bool guard_held = power.sleep_guard_required;
        const auto sequence = buttons::get_status().boot.press_sequence;
        const bool boot = sequence != replay_boot_sequence;
        replay_boot_sequence = sequence; // Consume disconnected presses too.
        if(available){
            if(valid && !charger_connected){
                const bool first = !window_open;
                if(!segment_open) begin_segment(guard_held);
                else observe_guard(guard_held);
                if(first) report.pmu_first = power;
                report.pmu_last = power;
            }else if(!valid){
                if(segment_open){
                    end_segment();
                    ++report.invalid_interruptions;
                }
            }else if(window_open){
                end_segment();
                report.pmu_reconnect = power;
                window_open = false;
                replay_available = true;
                print_report(report, false);
                print_current_pmu(power);
            }
        }
        // Independent of PMU validity/charger recognition. No logging from
        // BOOT during battery operation; normal application action untouched.
        if(!boot || !usb_host_connected) return;
        if(available && window_open){
            auto snapshot = report;
            capture_segment(snapshot, false);
            snapshot.pmu_reconnect = power; // current sample, NOT session end
            print_report(snapshot, false, true);
        }else if(available && replay_available){
            print_report(report, true);
        }else ESP_LOGI(tag, "No completed measurement; sleep collector available=%u", unsigned(available));
        print_current_pmu(power);
        axp2101::log_power_history();
        print_sdk_profiles();
    }
}
#endif
