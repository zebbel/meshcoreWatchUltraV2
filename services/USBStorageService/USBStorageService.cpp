#include "USBStorageService.h"
#include "UsbMsc.h"
#include "AXP2101.h"
#include "System.h"
#include "MeshCoreApp.h"
#include "MeshCorePower.h"
#include "PowerService.h"
#include "Startup.h"
#include "Scheduler.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic>

namespace services::usb_storage_service {
    namespace {
        namespace mesh = meshcore::power;
        namespace pmu = hardware::axp2101;
        namespace system = hardware::system;
        constexpr const char *tag = "USBStorage";
        constexpr int64_t settings_us = 30000000, drain_us = 30000000, enumerate_us = 10000000, transition_us = 30000000;
        constexpr uint32_t worker_stack = 8192;
        enum class Request : uint8_t { none, start, stop };
        enum class Retry : uint8_t { none, stop, resume };
        struct SettingsResult { uint32_t request = 0; esp_err_t error = ESP_OK; };

        portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
        Status state{}, published{}; // state: Main only; published: lock protected.
        Request pending = Request::none;
        SettingsResult settings_result{}; // WatchUI result, lock protected.
        uint32_t settings_sequence = 0; // Main only.
        bool automatic_request = false;
        bool initialized = false, auto_enabled = false; // lock protected
        bool connection_used = false, stop_requested = false, mode_selected = false;
        bool allow_resume_after_io_error = false, resume_pending = false;
        Retry retry = Retry::none;
        int64_t deadline = -1;

        // Only transient start/stop work uses this task; no permanent service
        // worker. The SDK can block on startup, SD commands or its I/O drain.
        bool job_running = false;
        transport::Job job = transport::Job::start;
        uint32_t expected_serial = 0;
        transport::Result job_result{};
        std::atomic<bool> job_done{false};

        void transition_worker(void *){
            job_result = job == transport::Job::start ? transport::start(expected_serial) : transport::stop();
            job_done.store(true, std::memory_order_release);
            scheduler::wake();
            vTaskDelete(nullptr);
        }

        bool launch(transport::Job operation, uint32_t serial = 0){
            if(job_running) return false;
            job = operation;
            expected_serial = serial;
            job_done.store(false, std::memory_order_relaxed);
            job_running = true;
            if(xTaskCreatePinnedToCore(transition_worker, "USBTransition", worker_stack, nullptr, 4, nullptr, 1) != pdPASS){
                job_running = false;
                return false;
            }
            deadline = scheduler::now_us() + transition_us;
            return true;
        }

        bool take_result(transport::Result &out){
            if(!job_running || !job_done.load(std::memory_order_acquire)) return false;
            out = job_result;
            job_running = false;
            deadline = -1;
            return true;
        }

        bool changed(const Status &a, const Status &b){
            return a.phase != b.phase || a.settings_request != b.settings_request || a.auto_enabled != b.auto_enabled || a.host_connected != b.host_connected ||
                a.can_start != b.can_start || a.enumerated != b.enumerated || a.serial_mode != b.serial_mode ||
                a.raw_owned != b.raw_owned || a.unexpected_disconnect != b.unexpected_disconnect ||
                a.retry_available != b.retry_available || a.error != b.error || a.recovery_error != b.recovery_error || a.io_error != b.io_error;
        }

        void publish(){
            portENTER_CRITICAL(&lock);
            if(changed(state, published)){ ++state.revision; published = state; }
            portEXIT_CRITICAL(&lock);
        }

        void select_mode(bool selected){
            if(mode_selected == selected) return;
            system::set_usb_storage_mode(selected);
            mode_selected = selected;
        }

        bool start_ready(bool pc_connected){
            if(!pc_connected || !meshcore::is_ready()) return false;
            const auto shutdown = power_service::get_status().phase;
            if(shutdown != power_service::Phase::idle && shutdown != power_service::Phase::failed) return false;
            const auto m = mesh::get_status();
            if(m.phase == mesh::Phase::draining || m.phase == mesh::Phase::quiescent || m.phase == mesh::Phase::resuming) return false;
            // Do not open a new USB session after a failed peripheral recovery.
            if(m.phase == mesh::Phase::failed && m.recovery_error != ESP_OK) return false;
            const auto storage = meshcore::get_storage_status();
            return storage.loaded && storage.card_known;
        }

        void set_error(esp_err_t error){
            if(state.error == ESP_OK && error != ESP_OK) state.error = error;
        }

        void finish_serial(){
            select_mode(false);
            system::set_usb_storage_guard(false);
            state.phase = Phase::serial;
            state.settings_request = 0;
            state.serial_mode = true;
            state.raw_owned = state.enumerated = false;
            deadline = -1;
            stop_requested = resume_pending = false;
            retry = Retry::none;
            ESP_LOGI(tag, "Serial/JTAG mode; result=%s, I/O=%s", esp_err_to_name(state.error), esp_err_to_name(state.io_error));
        }

        void fault(esp_err_t error, Retry action){
            state.phase = Phase::fault;
            deadline = -1;
            state.recovery_error = error;
            retry = action;
            resume_pending = false;
            if(state.serial_mode) select_mode(false);
            if(state.serial_mode && !state.raw_owned && !job_running) system::set_usb_storage_guard(false);
            ESP_LOGE(tag, "USB storage parked: %s, recovery=%s, I/O=%s", esp_err_to_name(state.error), esp_err_to_name(error), esp_err_to_name(state.io_error));
        }

        void finish_mesh_failure(const mesh::Status &m){
            set_error(m.error != ESP_OK ? m.error : ESP_ERR_INVALID_STATE);
            if(m.recovery_error != ESP_OK) fault(m.recovery_error, Retry::none);
            else finish_serial(); // Preparation failed but MeshCore restored itself.
        }

        void begin_resume(){
            system::set_usb_storage_guard(true);
            state.phase = Phase::resuming;
            resume_pending = false;
            deadline = scheduler::now_us() + transition_us;
            scheduler::wake();
        }

        void begin_stop(){
            system::set_usb_storage_guard(true);
            state.phase = Phase::stopping;
            stop_requested = false;
            if(!launch(transport::Job::stop)) fault(ESP_ERR_NO_MEM, Retry::stop);
        }

        void apply_result(const transport::Result &r){
            state.serial_mode = r.serial_mode;
            state.raw_owned = r.raw_owned;
            state.io_error = transport::io_error();
            if(state.serial_mode) select_mode(false);
        }

        void begin_settings_preparation(bool automatic){
            system::set_usb_storage_guard(true);
            connection_used = true; // One automatic attempt per observed VBUS connection.
            stop_requested = allow_resume_after_io_error = resume_pending = false;
            retry = Retry::none;
            state.error = state.recovery_error = state.io_error = ESP_OK;
            state.unexpected_disconnect = false;
            automatic_request = automatic;
            if(++settings_sequence == 0) ++settings_sequence;
            state.settings_request = settings_sequence;
            state.phase = Phase::saving_settings;
            deadline = scheduler::now_us() + settings_us;
        }

        void begin_start(){
            state.settings_request = 0;
            state.phase = Phase::preparing;
            deadline = scheduler::now_us() + drain_us;
            const auto e = mesh::suspend_for_usb(deadline);
            if(e != ESP_OK){ set_error(e); finish_serial(); }
            else ESP_LOGI(tag, "Preparing USB storage");
        }

        void step(bool pc_connected, bool absent, Request request, const SettingsResult &settings){
            if(absent){
                connection_used = false;
                if(state.phase == Phase::saving_settings || state.phase == Phase::preparing || state.phase == Phase::starting || state.phase == Phase::storage){
                    stop_requested = true;
                    state.unexpected_disconnect = true;
                }
            }

            if(request == Request::stop){
                // If a start was still queued or manual stop occurs with VBUS
                // present, suppress automatic re-entry until confirmed absence.
                if(!absent) connection_used = true;
                stop_requested = true;
            }

            switch(state.phase){
                case Phase::serial:
                    if(request == Request::stop){ stop_requested = false; break; }
                    if(request == Request::start || (state.auto_enabled && !connection_used && state.can_start)){
                        if(state.can_start) begin_settings_preparation(request != Request::start);
                        else set_error(ESP_ERR_INVALID_STATE);
                    }
                    break;

                case Phase::saving_settings:
                    // Keep the native USB and MeshCore running until the exact save completes.
                    if(stop_requested || (automatic_request && !state.auto_enabled)) finish_serial();
                    else if(scheduler::now_us() >= deadline){
                        set_error(ESP_ERR_TIMEOUT);
                        finish_serial();
                    }else if(!start_ready(pc_connected)){
                        set_error(ESP_ERR_INVALID_STATE);
                        finish_serial();
                    }else if(settings.request == state.settings_request){
                        if(settings.error == ESP_OK) begin_start();
                        else{
                            set_error(settings.error);
                            finish_serial();
                        }
                    }
                    break;

                case Phase::preparing: {
                    const auto m = mesh::get_status();
                    if(m.phase == mesh::Phase::failed){ finish_mesh_failure(m); break; }
                    if(m.purpose != mesh::Purpose::usb_storage){
                        set_error(ESP_ERR_INVALID_STATE);
                        fault(ESP_ERR_INVALID_STATE, Retry::none);
                        break;
                    }
                    if(stop_requested){ stop_requested = false; begin_resume(); break; }
                    if(m.phase == mesh::Phase::quiescent){
                        const auto storage = meshcore::get_storage_status();
                        if(m.error != ESP_OK || !storage.card_known || !pc_connected){
                            set_error(m.error != ESP_OK ? m.error : ESP_ERR_INVALID_STATE);
                            begin_resume();
                            break;
                        }
                        select_mode(true);
                        state.serial_mode = false; // No longer promise native serial until job completes.
                        state.phase = Phase::starting;
                        if(!launch(transport::Job::start, storage.card_serial)){
                            state.serial_mode = true;
                            select_mode(false);
                            set_error(ESP_ERR_NO_MEM);
                            begin_resume();
                        }
                    }else if(m.phase != mesh::Phase::draining){
                        set_error(ESP_ERR_INVALID_STATE);
                        fault(ESP_ERR_INVALID_STATE, Retry::none);
                    }else if(scheduler::now_us() >= deadline){
                        set_error(ESP_ERR_TIMEOUT);
                        begin_resume(); // Explicitly cancel any remaining drain.
                    }
                    break;
                }

                case Phase::starting: {
                    transport::Result r;
                    if(job_running){
                        if(!take_result(r)) break;
                        apply_result(r);
                        if(r.error != ESP_OK){
                            set_error(r.error);
                            if(r.retryable) begin_stop();
                            else fault(r.error, Retry::none);
                            break;
                        }
                        if(r.serial_mode || !r.raw_owned){
                            set_error(ESP_ERR_INVALID_STATE);
                            begin_stop();
                            break;
                        }
                        deadline = scheduler::now_us() + enumerate_us;
                    }
                    if(state.io_error != ESP_OK){ set_error(state.io_error); begin_stop(); }
                    else if(stop_requested || state.error != ESP_OK) begin_stop();
                    else if(transport::ever_enumerated()){
                        state.phase = Phase::storage;
                        deadline = -1;
                    }else if(scheduler::now_us() >= deadline){
                        set_error(ESP_ERR_TIMEOUT);
                        begin_stop();
                    }
                    break;
                }

                case Phase::storage:
                    if(state.io_error != ESP_OK){ set_error(state.io_error); begin_stop(); }
                    else if(stop_requested) begin_stop();
                    break;

                case Phase::stopping: {
                    transport::Result r;
                    if(!take_result(r)) break;
                    apply_result(r);
                    if(r.error != ESP_OK) fault(r.error, r.retryable ? Retry::stop : Retry::none);
                    else if(!r.serial_mode || r.raw_owned) fault(ESP_ERR_INVALID_STATE, Retry::none);
                    else if(state.io_error != ESP_OK && !allow_resume_after_io_error){
                        set_error(state.io_error);
                        fault(state.io_error, Retry::resume);
                    }else begin_resume();
                    break;
                }

                case Phase::resuming: {
                    auto m = mesh::get_status();
                    if(m.phase == mesh::Phase::idle && m.purpose == mesh::Purpose::none){
                        state.recovery_error = ESP_OK;
                        finish_serial();
                        break;
                    }
                    if(m.purpose != mesh::Purpose::usb_storage){
                        fault(ESP_ERR_INVALID_STATE, Retry::none);
                        break;
                    }
                    if(m.phase == mesh::Phase::failed){
                        // Unlike a failed preparation, a failed resume must not
                        // re-admit a new USB session after peripheral failure.
                        if(m.recovery_error != ESP_OK) fault(m.recovery_error, Retry::none);
                        else finish_mesh_failure(m);
                        break;
                    }
                    if(!resume_pending && (m.phase == mesh::Phase::draining || m.phase == mesh::Phase::quiescent)){
                        const auto error = mesh::resume_from_usb();
                        if(error == ESP_OK) resume_pending = true;
                        else{
                            m = mesh::get_status();
                            if(m.phase == mesh::Phase::draining || m.phase == mesh::Phase::quiescent) fault(error, Retry::resume);
                            // The MeshCore owner may have completed the drain
                            // cancellation between snapshot and request.
                            else scheduler::wake();
                        }
                    }else if(resume_pending && m.phase == mesh::Phase::quiescent && m.error != ESP_OK) fault(m.error, Retry::resume);
                    break;
                }

                case Phase::fault:
                    if(request == Request::stop && retry != Retry::none){
                        const auto action = retry;
                        retry = Retry::none;
                        state.recovery_error = ESP_OK;
                        allow_resume_after_io_error = true;
                        if(action == Retry::stop) begin_stop();
                        else begin_resume();
                    }
                    break;
            }
        }
    }

    void init(){
        portENTER_CRITICAL(&lock);
        initialized = true;
        published = state;
        portEXIT_CRITICAL(&lock);
        ESP_LOGI(tag, "USB storage ready; manual policy");
    }

    Status get_status(){
        portENTER_CRITICAL(&lock);
        auto copy = published;
        portEXIT_CRITICAL(&lock);
        return copy;
    }

    esp_err_t request_start(){
        portENTER_CRITICAL(&lock);
        const bool accepted = initialized && published.can_start && published.phase == Phase::serial && pending == Request::none;
        if(accepted) pending = Request::start;
        portEXIT_CRITICAL(&lock);
        if(!accepted) return ESP_ERR_INVALID_STATE;
        scheduler::wake();
        return ESP_OK;
    }

    esp_err_t request_stop(){
        portENTER_CRITICAL(&lock);
        const auto phase = published.phase;
        const bool accepted = initialized && (pending == Request::start || phase == Phase::saving_settings || phase == Phase::preparing || phase == Phase::starting ||
            phase == Phase::storage || (phase == Phase::fault && published.retry_available));
        if(accepted) pending = Request::stop;
        portEXIT_CRITICAL(&lock);
        if(!accepted) return ESP_ERR_INVALID_STATE;
        scheduler::wake();
        return ESP_OK;
    }

    void set_auto_enabled(bool enabled){
        portENTER_CRITICAL(&lock);
        const bool wake = initialized && auto_enabled != enabled;
        auto_enabled = enabled;
        portEXIT_CRITICAL(&lock);
        if(wake) scheduler::wake();
    }

    esp_err_t report_settings_saved(uint32_t request, esp_err_t result){
        portENTER_CRITICAL(&lock);
        const bool accepted = initialized && request != 0 && published.phase == Phase::saving_settings && published.settings_request == request && settings_result.request != request;
        if(accepted) settings_result = {request, result};
        portEXIT_CRITICAL(&lock);
        if(!accepted) return ESP_ERR_INVALID_STATE;
        scheduler::wake();
        return ESP_OK;
    }

    void loop(){
        if(!startup::is_ready()) return;
        portENTER_CRITICAL(&lock);
        const auto request = pending;
        const auto settings = settings_result;
        pending = Request::none;
        state.auto_enabled = auto_enabled;
        portEXIT_CRITICAL(&lock);

        const auto battery = pmu::get_battery_state();
        const bool absent = battery.vbus == pmu::VbusPresence::absent;
        state.host_connected = system::usb_host_connected();
        const bool pc_connected = state.host_connected && battery.vbus == pmu::VbusPresence::present;
        state.can_start = state.phase == Phase::serial && start_ready(pc_connected);
        if(state.phase == Phase::starting || state.phase == Phase::storage || state.phase == Phase::stopping){
            state.enumerated = !absent && transport::enumerated();
            // The start worker resets the previous session's error before
            // acquiring raw storage. Only consume its new result once finished.
            if(state.phase != Phase::starting || !job_running) state.io_error = transport::io_error();
        }
        step(pc_connected, absent, request, settings);

        // A delayed SDK/SD operation is not permission to clear ownership.
        // Leave the in-flight job untouched, report timeout, then reconcile
        // its eventual result. No timeout calls a forced reset or remount.
        if(deadline >= 0){
            if(scheduler::now_us() < deadline) scheduler::request_deadline(deadline);
            else if(job_running || state.phase == Phase::resuming){
                set_error(ESP_ERR_TIMEOUT);
                deadline = -1;
            }
        }
        state.can_start = state.phase == Phase::serial && start_ready(pc_connected);
        state.retry_available = state.phase == Phase::fault && retry != Retry::none;
        publish();
    }
}
