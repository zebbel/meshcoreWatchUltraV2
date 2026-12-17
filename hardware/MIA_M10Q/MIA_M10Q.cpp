#include "MIA_M10Q.h"
#include "UbxProtocol.h"
#include "AXP2101.h"
#include "Board.h"
#include "Scheduler.h"
#include "Startup.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "PowerLockDiagnostics.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <algorithm>
#include <atomic>
#include <cstring>

namespace hardware::gps {
namespace {
    constexpr const char *tag="MIA_M10Q";
    constexpr uart_port_t port=UART_NUM_1; // UART0 is not used by GPS; USB Serial/JTAG remains console.
    constexpr int baud=38400;
    constexpr size_t rx_buffer_size=2048;
    constexpr int event_queue_size=24;
    constexpr unsigned max_config_attempts=3;
    constexpr int64_t config_retry_us=2000000;
    constexpr int64_t stream_timeout_us=3000000;
    constexpr int64_t poll_period_us=1000000;
    // A reply may be tied to the next navigation epoch. Hold the guard until the
    // individual reply completes or its deadline expires; never pipeline polls.
    constexpr int64_t poll_timeout_us=2000000;
    constexpr int64_t slow_poll_cycle_us=800000;
    constexpr int64_t stream_initial_lead_us=250000;
    constexpr int64_t stream_max_lead_us=600000;
    constexpr int64_t stream_min_idle_us=100000;
    constexpr int64_t utc_window_retry_us=5000000;
    constexpr int worker_core=1; // Allocate/free the UART ISR from the same owning core.
    constexpr uint32_t worker_stack=5120; // ESP-IDF stack sizes are bytes.
    constexpr UBaseType_t worker_priority=4;
    constexpr auto rail=axp2101::Rail::gps;

    char consumers[max_consumers][max_consumer_name+1]{};
    Snapshot snapshot{};
    StaticSemaphore_t lifecycle_storage{}, data_storage{}, done_storage{};
    SemaphoreHandle_t lifecycle_mutex=nullptr, data_mutex=nullptr, done=nullptr;
    portMUX_TYPE creation_lock=portMUX_INITIALIZER_UNLOCKED;
    // lifecycle mutex serializes registry, task creation and joining. Data mutex protects
    // snapshots and queue handle lifetime; the worker never takes the lifecycle mutex.
    SemaphoreHandle_t mutex(SemaphoreHandle_t &handle, StaticSemaphore_t &storage) {
        portENTER_CRITICAL(&creation_lock);
        if (!handle) handle=xSemaphoreCreateMutexStatic(&storage);
        auto result=handle;
        portEXIT_CRITICAL(&creation_lock);
        return result;
    }
    class Guard {
    public:
        Guard(SemaphoreHandle_t &handle, StaticSemaphore_t &storage):
            handle_(mutex(handle,storage)), held(handle_ && xSemaphoreTake(handle_,portMAX_DELAY)==pdTRUE) {}
        ~Guard() { if (held) xSemaphoreGive(handle_); }
        Guard(const Guard &)=delete;
        Guard &operator=(const Guard &)=delete;
    private:
        SemaphoreHandle_t handle_;
    public:
        const bool held;
    };
    struct DataGuard : Guard { DataGuard():Guard(data_mutex,data_storage) {} };
    struct LifeGuard : Guard { LifeGuard():Guard(lifecycle_mutex,lifecycle_storage) {} };

    TaskHandle_t worker=nullptr; // Lifecycle owner only.
    QueueHandle_t uart_queue=nullptr; // Published under DataGuard while safe to send.
    std::atomic<bool> stop_requested{false}, utc_sample_requested{false};
    bool cleanup_retry_needed=false, join_ack_received=false; // Lifecycle owner only.

    bool valid_name(const char *name) { return name && name[0] && strnlen(name,max_consumer_name+1)<=max_consumer_name; }
    int find_consumer(const char *name) {
        for (size_t i=0;i<max_consumers;++i)
            if (consumers[i][0] && std::strcmp(consumers[i],name)==0) return static_cast<int>(i);
        return -1;
    }
    int free_consumer() {
        for (size_t i=0;i<max_consumers;++i) if (!consumers[i][0]) return static_cast<int>(i);
        return -1;
    }
    void invalidate_current() { snapshot.position.current=false; snapshot.utc.current=false; snapshot.satellites.valid=false; }
    TickType_t wait_ticks(int64_t remaining_us) {
        if (remaining_us<=0) return 0;
        const auto ticks=(static_cast<uint64_t>(remaining_us)*configTICK_RATE_HZ+999999)/1000000;
        return static_cast<TickType_t>(std::min<uint64_t>(ticks,static_cast<uint64_t>(portMAX_DELAY)-1));
    }
    void set_state(State state, esp_err_t error=ESP_OK) {
        { DataGuard guard; if (!guard.held) return; snapshot.state=state; snapshot.last_error=error;
          if (state==State::fault || state==State::stopping || state==State::off) invalidate_current(); }
        scheduler::wake();
    }

    // All SDK UART, GPIO and rail operations are performed by the same pinned worker.
    // This object lives on the worker stack across cleanup retries.
    struct Resources {
        esp_pm_lock_handle_t pm=nullptr;
        bool pm_held=false, power_attempted=false, uart_installed=false, pins_touched=false;
        QueueHandle_t queue=nullptr;

        esp_err_t acquire_guard() {
            if (pm_held) return ESP_OK;
            const auto err=power_lock_diagnostics::acquire(pm, power_lock_diagnostics::Id::gps_uart);
            if (err!=ESP_OK) return err;
            pm_held=true;
            { DataGuard guard; if (guard.held) snapshot.sleep_guard_active=true; }
            return ESP_OK;
        }
        esp_err_t release_guard() {
            if (!pm_held) return ESP_OK;
            const auto err=power_lock_diagnostics::release(pm, power_lock_diagnostics::Id::gps_uart);
            if (err!=ESP_OK) return err;
            pm_held=false;
            { DataGuard guard; if (guard.held) snapshot.sleep_guard_active=false; }
            return ESP_OK;
        }
        esp_err_t start() {
            auto err=esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP,0,"gps_uart",&pm);
            if (err!=ESP_OK) return err;
            if ((err=acquire_guard())!=ESP_OK) return err;
            if (stop_requested.load()) return ESP_OK;
            power_attempted=true;
            err=axp2101::set_power(rail,true);
            { DataGuard guard; if (guard.held) {
                snapshot.power_known=err==ESP_OK;
                if (err==ESP_OK) snapshot.powered=true;
            } }
            if (err!=ESP_OK || stop_requested.load()) return err;

            err=uart_driver_install(port,rx_buffer_size,0,event_queue_size,&queue,0);
            if (err!=ESP_OK) return err;
            uart_installed=true;
            { DataGuard guard; if (guard.held) snapshot.uart_active=true; }
            uart_config_t config{};
            config.baud_rate=baud;
            config.data_bits=UART_DATA_8_BITS;
            config.parity=UART_PARITY_DISABLE;
            config.stop_bits=UART_STOP_BITS_1;
            config.flow_ctrl=UART_HW_FLOWCTRL_DISABLE;
            config.source_clk=UART_SCLK_XTAL; // Stable across CPU/APB frequency changes.
            if ((err=uart_param_config(port,&config))!=ESP_OK) return err;
            pins_touched=true;
            if ((err=uart_set_pin(port,board::pins::gps_tx,board::pins::gps_rx,
                                UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE,
                                UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE))!=ESP_OK) return err;
            if ((err=uart_set_rx_timeout(port,2))!=ESP_OK) return err;
            if ((err=uart_flush_input(port))!=ESP_OK) return err;
            xQueueReset(queue);
            { DataGuard guard; if (guard.held) uart_queue=queue; }
            return ESP_OK;
        }

        esp_err_t cleanup() {
            // Shutdown may be requested while the UART is idle and the PM guard released.
            if (uart_installed || pins_touched || power_attempted) {
                const auto err=acquire_guard();
                if (err!=ESP_OK) return err;
            }
            // Prevent senders from touching a deleted UART queue.
            { DataGuard guard; if (guard.held) uart_queue=nullptr; }
            if (uart_installed) {
                const auto err=uart_driver_delete(port);
                if (err!=ESP_OK) return err;
                uart_installed=false;
                queue=nullptr;
                { DataGuard guard; if (guard.held) snapshot.uart_active=false; }
            }
            // Remove the driven UART output before cutting receiver power (no back-power).
            // GPIO13/PPS is not used or configured; the GPS backup rail is never touched.
            if (pins_touched) {
                for (auto pin : {board::pins::gps_tx,board::pins::gps_rx}) {
                    auto err=gpio_reset_pin(pin);
                    if (err!=ESP_OK) return err;
                    if ((err=gpio_set_direction(pin,GPIO_MODE_INPUT))!=ESP_OK) return err;
                    if ((err=gpio_set_pull_mode(pin,GPIO_FLOATING))!=ESP_OK) return err;
                }
                pins_touched=false;
            }
            if (power_attempted) {
                const auto err=axp2101::set_power(rail,false);
                { DataGuard guard; if (guard.held) {
                    snapshot.power_known=err==ESP_OK;
                    if (err==ESP_OK) snapshot.powered=false;
                } }
                if (err!=ESP_OK) return err;
                power_attempted=false;
            }
            const auto released=release_guard();
            if (released!=ESP_OK) return released;
            if (pm) {
                const auto err=esp_pm_lock_delete(pm);
                if (err!=ESP_OK) return err;
                pm=nullptr;
            }
            return ESP_OK;
        }
    };

    void record_uart_error() {
        DataGuard guard;
        if (guard.held) ++snapshot.uart_errors;
    }
    void record_parse_error(detail::ParseResult result) {
        DataGuard guard;
        if (!guard.held) return;
        if (result==detail::ParseResult::checksum_error) ++snapshot.checksum_errors;
        else if (result==detail::ParseResult::oversize) ++snapshot.oversize_frames;
    }
    void store_pvt(const detail::Pvt &pvt, int64_t now, bool timed_utc, bool new_epoch=true) {
        {
            DataGuard guard;
            if (!guard.held || stop_requested.load()) return;
            ++snapshot.pvt_frames;
            snapshot.last_pvt_us=now;
            snapshot.latest_fix=pvt.fix;
            snapshot.satellites_used=pvt.satellites;
            snapshot.navigation_epoch_ms=pvt.epoch_ms;
            // A repeated polled navigation epoch is not a newer position.
            if (pvt.position.current) {
                if (new_epoch) snapshot.position=pvt.position;
            } else snapshot.position.current=false;
            // A poll returns the last completed epoch, potentially nearly a second old.
            // Never stamp that UTC with the receive time. Only a naturally emitted
            // PVT refreshes the timed UTC observation used by TimeService.
            if (pvt.utc.current) {
                if (timed_utc) snapshot.utc=pvt.utc;
            } else snapshot.utc.current=false;
            snapshot.state=(pvt.position.current || pvt.utc.current) ? State::running : State::acquiring;
        }
        // Main can satisfy an on-demand request immediately. Consumers pull the snapshot;
        // routine navigation samples are not placed in the global EventBus queue.
        scheduler::wake();
    }

    void store_satellites(const SatelliteStatus &satellites) {
        { DataGuard guard; if (guard.held && !stop_requested.load())
            snapshot.satellites=satellites; }
        scheduler::wake();
    }

    // Only the pinned worker calls these helpers, with the no-light-sleep guard held.
    esp_err_t reset_rx(QueueHandle_t queue, detail::Parser &parser) {
        const auto err=uart_flush_input(port);
        if (err!=ESP_OK) return err;
        xQueueReset(queue);
        parser.reset();
        return ESP_OK;
    }

    // A caller supplies the completion criterion for valid frames. Always process the
    // remainder of an already-read chunk before returning, including any second frame.
    template<class Receive>
    esp_err_t receive_until(QueueHandle_t queue, detail::Parser &parser,
                            int64_t deadline, Receive receive) {
        uint8_t bytes[256]{};
        while (!stop_requested.load()) {
            const auto remaining=deadline-esp_timer_get_time();
            if (remaining<=0) return ESP_ERR_TIMEOUT;
            uart_event_t event{};
            // UART events are notifications, not a byte-accounting contract. If a
            // large frame spans the processing budget, drain remaining buffered
            // bytes even when another UART_DATA notification was coalesced/lost.
            if (xQueueReceive(queue,&event,0)!=pdTRUE) {
                size_t pending=0;
                const auto err=uart_get_buffered_data_len(port,&pending);
                if (err!=ESP_OK) return err;
                if (pending) event.type=UART_DATA;
                else if (xQueueReceive(queue,&event,wait_ticks(remaining))!=pdTRUE) continue;
            }
            if (stop_requested.load()) return ESP_OK;
            if (event.type==UART_FIFO_OVF || event.type==UART_BUFFER_FULL) {
                record_uart_error();
                const auto err=reset_rx(queue,parser);
                if (err!=ESP_OK) return err;
                continue;
            }
            if (event.type==UART_PARITY_ERR || event.type==UART_FRAME_ERR || event.type==UART_BREAK) {
                record_uart_error(); parser.reset(); continue;
            }
            if (event.type!=UART_DATA) continue;
            size_t budget=rx_buffer_size;
            bool complete=false;
            while (budget && !stop_requested.load()) {
                size_t available=0;
                const auto err=uart_get_buffered_data_len(port,&available);
                if (err!=ESP_OK) return err;
                const size_t amount=std::min({available,budget,sizeof bytes});
                if (!amount) break;
                const int got=uart_read_bytes(port,bytes,static_cast<uint32_t>(amount),0);
                if (got<0) return ESP_FAIL;
                if (!got) break;
                budget-=static_cast<size_t>(got);
                for (int i=0;i<got && !stop_requested.load();++i) {
                    const auto result=parser.feed(bytes[i]);
                    if (result==detail::ParseResult::none) continue;
                    if (result!=detail::ParseResult::frame) { record_parse_error(result); continue; }
                    if (receive(parser.frame(),esp_timer_get_time())) complete=true;
                }
            }
            if (complete) return ESP_OK;
        }
        return ESP_OK;
    }

    esp_err_t configure_receiver(QueueHandle_t queue, detail::Parser &parser,
                                 const uint8_t *cfg, size_t cfg_len, bool initial=false) {
        if (!cfg_len) return ESP_ERR_INVALID_SIZE;
        for (unsigned attempt=1;attempt<=max_config_attempts && !stop_requested.load();++attempt) {
            if (initial) {
                DataGuard guard;
                if (guard.held) snapshot.configuration_attempts=attempt;
            }
            const auto reset=reset_rx(queue,parser);
            if (reset!=ESP_OK) return reset;
            if (uart_write_bytes(port,cfg,cfg_len)!=static_cast<int>(cfg_len)) return ESP_FAIL;
            bool rejected=false;
            const auto result=receive_until(queue,parser,esp_timer_get_time()+config_retry_us,
                [&](const detail::Frame &frame,int64_t) {
                    if (frame.cls!=detail::ack_class || frame.size!=2 ||
                        frame.payload[0]!=detail::cfg_class || frame.payload[1]!=detail::valset_id)
                        return false;
                    if (frame.id==detail::nak_id) { rejected=true; return true; }
                    return frame.id==detail::ack_id;
                });
            if (rejected) {
                ESP_LOGE(tag,"Receiver rejected CFG-VALSET");
                return ESP_ERR_INVALID_RESPONSE;
            }
            if (result!=ESP_ERR_TIMEOUT) return result;
        }
        if (stop_requested.load()) return ESP_OK;
        ESP_LOGE(tag,"CFG-VALSET acknowledgement timeout");
        return ESP_ERR_TIMEOUT;
    }

    bool utc_eligible(const Utc &utc) {
        return utc.current && utc.accuracy_ns<=100000000U &&
            (!utc.confirmation_available || (utc.confirmed_date && utc.confirmed_time));
    }

    // Polling cannot establish the host receipt time of the GNSS epoch. On demand,
    // enable only natural PVT output, await a new epoch, then disable it again.
    // The existing time-source quality/validity checks still live in TimeService.
    esp_err_t capture_utc(QueueHandle_t queue, detail::Parser &parser, uint32_t &previous_epoch) {
        uint8_t cfg[32]{};
        auto err=configure_receiver(queue,parser,cfg,
            detail::build_pvt_output_configuration(cfg,sizeof cfg,true));
        if (err!=ESP_OK || stop_requested.load()) return err;
        bool captured=false;
        err=receive_until(queue,parser,esp_timer_get_time()+config_retry_us,
            [&](const detail::Frame &frame,int64_t received) {
                detail::Pvt pvt{};
                if (!detail::decode_pvt(frame,received,pvt) || pvt.epoch_ms==previous_epoch) return false;
                previous_epoch=pvt.epoch_ms;
                const bool valid=utc_eligible(pvt.utc);
                if (valid) utc_sample_requested.store(false);
                store_pvt(pvt,received,true);
                captured=captured || valid;
                return valid;
            });
        if (stop_requested.load()) return ESP_OK;
        if (err!=ESP_OK && err!=ESP_ERR_TIMEOUT) return err;
        // A temporary loss of usable UTC is not a position/receiver fault.
        if (!captured) utc_sample_requested.store(true);
        return configure_receiver(queue,parser,cfg,
            detail::build_pvt_output_configuration(cfg,sizeof cfg,false));
    }

    // Track a complete PVT/SAT pair, regardless of which message arrives first.
    // Back-calculate a conservative burst beginning from both message lengths and
    // completion times. 8N1 requires ten wire bits per byte at the configured baud.
    struct StreamPair {
        bool have_pvt=false, have_sat=false;
        uint32_t pvt_epoch=0, sat_epoch=0;
        int64_t pvt_end=0, sat_end=0, pvt_wire=0, sat_wire=0;

        void observe(bool is_pvt, uint32_t epoch, size_t payload, int64_t received) {
            const int64_t wire=(static_cast<int64_t>(payload+8)*10000000+baud-1)/baud;
            if (is_pvt) {
                have_pvt=true; pvt_epoch=epoch; pvt_end=received; pvt_wire=wire;
            } else {
                have_sat=true; sat_epoch=epoch; sat_end=received; sat_wire=wire;
            }
        }
        bool complete() const { return have_pvt && have_sat && pvt_epoch==sat_epoch; }
        int64_t end() const { return std::max(pvt_end,sat_end); }
        int64_t start() const {
            return std::min({pvt_end-pvt_wire,sat_end-sat_wire,end()-pvt_wire-sat_wire});
        }
    };

    // If polling is unreliable, learn the phase of automatic 1 Hz output and
    // wake *before* each expected burst. No UART RX wakeup or PPS is needed.
    // A missed/early burst or unstable timing reverts to fully guarded reception
    // until two matching PVT/SAT bursts establish a stable phase again.
    esp_err_t run_stream(Resources &resources, detail::Parser &parser) {
        const auto queue=resources.queue;
        uint8_t cfg[64]{};
        auto err=configure_receiver(queue,parser,cfg,
            detail::build_configuration(cfg,sizeof cfg,true));
        if (err!=ESP_OK || stop_requested.load()) return err;
        ESP_LOGI(tag,"Using 1 Hz streaming; learning UART burst timing");

        int64_t last_pvt=esp_timer_get_time(), last_burst=-1, window_deadline=0;
        int64_t lead=stream_initial_lead_us;
        unsigned stable=0;
        bool synchronized=false;
        StreamPair pair{};
        auto resync=[&](const char *reason) {
            if (synchronized) ESP_LOGW(tag,"Stream timing lost (%s); reacquiring",reason);
            synchronized=false; stable=0; last_burst=-1; window_deadline=0;
            pair=StreamPair{};
            lead=std::min(stream_max_lead_us,lead+100000);
        };

        while (!stop_requested.load()) {
            const auto deadline=last_pvt+stream_timeout_us;
            const auto receive_deadline=window_deadline ? std::min(deadline,window_deadline) : deadline;
            bool matched=false;
            int64_t burst_start=0, burst_end=0;
            err=receive_until(queue,parser,receive_deadline,
                [&](const detail::Frame &frame,int64_t received) {
                    detail::Pvt pvt{};
                    if (detail::decode_pvt(frame,received,pvt)) {
                        last_pvt=received;
                        if (utc_eligible(pvt.utc)) utc_sample_requested.store(false);
                        store_pvt(pvt,received,true);
                        pair.observe(true,pvt.epoch_ms,frame.size,received);
                    } else {
                        SatelliteStatus satellites{};
                        if (!detail::decode_sat(frame,received,satellites)) return false;
                        store_satellites(satellites);
                        pair.observe(false,satellites.epoch_ms,frame.size,received);
                    }
                    if (pair.complete()) {
                        matched=true; burst_start=pair.start(); burst_end=pair.end();
                        pair=StreamPair{};
                    }
                    // Re-evaluate the PVT watchdog after every valid message.
                    return true;
                });
            if (stop_requested.load()) break;
            if (err==ESP_ERR_TIMEOUT) {
                if (esp_timer_get_time()-last_pvt>=stream_timeout_us) {
                    ESP_LOGE(tag,"NAV-PVT stream timeout"); return err;
                }
                resync("expected burst not complete");
                continue;
            }
            if (err!=ESP_OK) return err;
            if (!matched) continue;
            window_deadline=0;

            if (last_burst>=0 && burst_start-last_burst>=750000 &&
                burst_start-last_burst<=1250000) {
                if (stable<2) ++stable;
            } else {
                if (synchronized) resync("phase changed");
                stable=1;
            }
            last_burst=burst_start;
            if (stable<2) continue;
            const auto next_start=burst_start+poll_period_us;
            const auto wake_at=next_start-lead;
            // Do not sleep if the burst filled the available slot or another message
            // has already begun. Never discard an in-progress valid frame to sleep.
            if (wake_at-esp_timer_get_time()<stream_min_idle_us || !parser.at_boundary()) continue;
            size_t buffered=0;
            if ((err=uart_get_buffered_data_len(port,&buffered))!=ESP_OK) return err;
            if (buffered || pair.have_pvt || pair.have_sat) continue;

            // Drop only stale queue notifications for the completed burst, not RX data.
            xQueueReset(queue);
            if (stop_requested.load()) break;
            if (!synchronized) {
                ESP_LOGI(tag,"Stream synchronized; light sleep allowed between bursts (lead=%lld ms)",
                         static_cast<long long>(lead/1000));
                synchronized=true;
            }
            if ((err=resources.release_guard())!=ESP_OK) return err;
            bool early=false;
            uart_event_t event{};
            while (!stop_requested.load() && esp_timer_get_time()<wake_at) {
                if (xQueueReceive(queue,&event,wait_ticks(wake_at-esp_timer_get_time()))==pdTRUE &&
                    event.type!=UART_EVENT_MAX) {
                    early=true; break;
                }
            }
            if (stop_requested.load()) break;
            if ((err=resources.acquire_guard())!=ESP_OK) return err;
            if ((err=uart_get_buffered_data_len(port,&buffered))!=ESP_OK) return err;
            if (early || buffered) {
                // Unexpected activity without the guard may contain a damaged or
                // delayed frame. Do not use it as a timed UTC observation.
                if (early && event.type!=UART_DATA) record_uart_error();
                if ((err=reset_rx(queue,parser))!=ESP_OK) return err;
                resync("UART activity before wake window");
                continue;
            }
            // Permit variable satellite frame length and modest phase jitter.
            // If either frame is absent, stay awake and re-learn rather than guess.
            window_deadline=next_start+std::max<int64_t>(450000,burst_end-burst_start+250000);
        }
        return ESP_OK;
    }

    esp_err_t run_receiver(Resources &resources) {
        // Keep the variable-length frame buffer off the GPS worker stack.
        static detail::Parser parser;
        const auto queue=resources.queue;
        parser.reset();
        uint8_t cfg[64]{};
        auto err=configure_receiver(queue,parser,cfg,
            detail::build_configuration(cfg,sizeof cfg),true);
        if (err!=ESP_OK || stop_requested.load()) return err;
        { DataGuard guard; if (guard.held && !stop_requested.load()) {
            snapshot.configured=true; snapshot.state=State::acquiring;
        } }
        scheduler::wake();
        ESP_LOGI(tag,"GNSS sequential polling; 2 s reply timeout, 1 Hz target");
        uint8_t polls[2*detail::poll_size]{};
        if (!detail::build_poll(polls,sizeof polls,detail::nav_class,detail::pvt_id) ||
            !detail::build_poll(polls+detail::poll_size,detail::poll_size,detail::nav_class,detail::sat_id))
            return ESP_ERR_INVALID_SIZE;

        int64_t last_pvt=esp_timer_get_time(), next_utc_window=0;
        uint32_t last_epoch=0;
        bool have_epoch=false, poll_replies_logged=false;
        unsigned sat_misses=0, slow_cycles=0;
        while (!stop_requested.load()) {
            if ((err=resources.acquire_guard())!=ESP_OK) return err;
            if (stop_requested.load()) break;
            if ((err=reset_rx(queue,parser))!=ESP_OK) return err;
            const auto start=esp_timer_get_time();
            if (uart_write_bytes(port,polls,detail::poll_size)!=static_cast<int>(detail::poll_size)) return ESP_FAIL;
            bool got_pvt=false, got_sat=false, usable_utc=false;
            auto receive=[&](const detail::Frame &frame,int64_t received) {
                detail::Pvt pvt{};
                if (detail::decode_pvt(frame,received,pvt)) {
                    got_pvt=true; last_pvt=received;
                    usable_utc=utc_eligible(pvt.utc);
                    const bool new_epoch=!have_epoch || pvt.epoch_ms!=last_epoch;
                    have_epoch=true; last_epoch=pvt.epoch_ms;
                    store_pvt(pvt,received,false,new_epoch);
                } else {
                    SatelliteStatus satellites{};
                    if (detail::decode_sat(frame,received,satellites)) {
                        got_sat=true;
                        store_satellites(satellites);
                    }
                }
            };
            // Only NAV-PVT is outstanding here. Ignore other messages for
            // completion, but preserve their diagnostic data if present.
            err=receive_until(queue,parser,std::min(start+poll_timeout_us,last_pvt+stream_timeout_us),
                [&](const detail::Frame &frame,int64_t received) {
                    receive(frame,received); return got_pvt;
                });
            if (stop_requested.load()) break;
            if (err!=ESP_OK && err!=ESP_ERR_TIMEOUT) return err;
            if (!got_pvt) {
                ESP_LOGW(tag,"NAV-PVT poll reply timed out");
                if (esp_timer_get_time()-last_pvt>=stream_timeout_us) {
                    ESP_LOGW(tag,"GNSS polling timed out (NAV-PVT); trying synchronized streaming");
                    return run_stream(resources,parser);
                }
                // Retry PVT; do not send a SAT request while PVT is unanswered.
                continue;
            }
            const auto sat_start=esp_timer_get_time();
            got_sat=false; // Require a response to this separate request.
            if (uart_write_bytes(port,polls+detail::poll_size,detail::poll_size)!=static_cast<int>(detail::poll_size)) return ESP_FAIL;
            err=receive_until(queue,parser,std::min(sat_start+poll_timeout_us,last_pvt+stream_timeout_us),
                [&](const detail::Frame &frame,int64_t received) {
                    receive(frame,received); return got_sat;
                });
            if (stop_requested.load()) break;
            if (err!=ESP_OK && err!=ESP_ERR_TIMEOUT) return err;
            if (got_sat && !poll_replies_logged) {
                ESP_LOGI(tag,"GNSS sequential replies received (PVT=%lld ms, SAT=%lld ms)",
                         static_cast<long long>((sat_start-start)/1000),
                         static_cast<long long>((esp_timer_get_time()-sat_start)/1000));
                poll_replies_logged=true;
            }
            sat_misses=got_sat ? 0 : sat_misses+1;
            if (!got_sat) ESP_LOGW(tag,"NAV-SAT poll reply timed out (%u/3)",sat_misses);
            // Even successful but persistently slow polls leave insufficient idle
            // time. Prefer timed streaming when polling cannot save useful power.
            slow_cycles=got_sat && esp_timer_get_time()-start>=slow_poll_cycle_us ? slow_cycles+1 : 0;
            if (sat_misses>=3 || slow_cycles>=3) {
                ESP_LOGW(tag,"GNSS polling unsuitable (%s); trying synchronized streaming",
                         sat_misses>=3 ? "NAV-SAT timeout" : "slow replies");
                return run_stream(resources,parser);
            }
            if (got_pvt && usable_utc && esp_timer_get_time()>=next_utc_window &&
                utc_sample_requested.exchange(false)) {
                if ((err=capture_utc(queue,parser,last_epoch))!=ESP_OK) return err;
                if (stop_requested.load()) break;
                // The time window may exceed one normal poll period. Resume immediately.
                last_pvt=esp_timer_get_time();
                next_utc_window=last_pvt+utc_window_retry_us;
            }
            if ((err=resources.release_guard())!=ESP_OK) return err;
            // No regular UART data is expected here. Do not rely on UART wakeup:
            // a wake-triggering RX character may be lost on the ESP32-S3.
            // Queue wait still allows last-owner release to interrupt the idle period.
            const auto next=start+poll_period_us;
            while (!stop_requested.load() && esp_timer_get_time()<next) {
                uart_event_t ignored{};
                xQueueReceive(queue,&ignored,wait_ticks(next-esp_timer_get_time()));
            }
        }
        return ESP_OK;
    }

    void worker_main(void *) {
        Resources resources;
        esp_err_t error=resources.start();
        if (error==ESP_OK && !stop_requested.load()) error=run_receiver(resources);
        if (error!=ESP_OK) ESP_LOGE(tag,"Worker stopped: %s",esp_err_to_name(error));
        set_state(error==ESP_OK ? State::stopping : State::fault,error);
        // On startup/stream failure, turn off hardware even while owners still exist.
        // They are notified of the fault and must release ownership. Retain the task
        // only until join; if cleanup failed, retry only on a subsequent release.
        for (;;) {
            const auto cleanup_error=resources.cleanup();
            {
                DataGuard guard;
                if (guard.held) {
                    snapshot.cleanup_error=cleanup_error;
                    snapshot.configured=false;
                    invalidate_current();
                    if (cleanup_error!=ESP_OK) snapshot.state=State::fault;
                }
            }
            if (cleanup_error!=ESP_OK) ESP_LOGE(tag,"Cleanup failed: %s",esp_err_to_name(cleanup_error));
            scheduler::wake();
            xSemaphoreGive(done);
            if (cleanup_error==ESP_OK) {
                // No UART, PMU or other SDK resources are used after this point.
                // The lifecycle owner waits until this task is suspended before deleting it.
                for (;;) vTaskSuspend(nullptr);
            }
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        }
    }

    esp_err_t stop_and_join() {
        stop_requested.store(true);
        {
            DataGuard guard;
            if (!guard.held) return ESP_ERR_NO_MEM;
            invalidate_current();
            if (snapshot.state!=State::fault) snapshot.state=State::stopping;
            // The extra event only wakes the worker; it is not interpreted as UART data.
            // A full queue is already readable. Queue deletion is serialized by DataGuard.
            if (uart_queue) {
                uart_event_t wake{};
                wake.type=UART_EVENT_MAX;
                xQueueSend(uart_queue,&wake,0);
            }
        }
        if (cleanup_retry_needed) {
            xTaskNotifyGive(worker);
            cleanup_retry_needed=false;
        }
        if (!join_ack_received) {
            if (xSemaphoreTake(done,pdMS_TO_TICKS(5000))!=pdTRUE) {
                set_state(State::fault,ESP_ERR_TIMEOUT);
                ESP_LOGE(tag,"Worker shutdown timed out; ownership retained");
                return ESP_ERR_TIMEOUT;
            }
            esp_err_t result=ESP_FAIL;
            { DataGuard guard; if (guard.held) result=snapshot.cleanup_error; }
            if (result!=ESP_OK) { cleanup_retry_needed=true; return result; }
            join_ack_received=true;
        }
        const auto deadline=esp_timer_get_time()+500000;
        while (eTaskGetState(worker)!=eSuspended) {
            if (esp_timer_get_time()>=deadline) {
                set_state(State::fault,ESP_ERR_TIMEOUT);
                return ESP_ERR_TIMEOUT;
            }
            vTaskDelay(1);
        }
        vTaskDelete(worker);
        worker=nullptr;
        join_ack_received=false;
        cleanup_retry_needed=false;
        return ESP_OK;
    }
}

esp_err_t request(const char *consumer) {
    if (!valid_name(consumer)) return ESP_ERR_INVALID_ARG;
    if (!startup::is_ready()) return ESP_ERR_INVALID_STATE;
    LifeGuard lifecycle;
    if (!lifecycle.held) return ESP_ERR_NO_MEM;
    if (find_consumer(consumer)>=0) return ESP_ERR_INVALID_STATE;
    const int slot=free_consumer();
    if (slot<0) return ESP_ERR_NO_MEM;
    {
        DataGuard guard;
        if (!guard.held) return ESP_ERR_NO_MEM;
        if (snapshot.state==State::fault || snapshot.state==State::stopping) return ESP_ERR_INVALID_STATE;
        if (worker) {
            std::strcpy(consumers[slot],consumer);
            ++snapshot.active_consumers;
            return ESP_OK;
        }
        if (snapshot.state!=State::off || snapshot.active_consumers!=0) return ESP_ERR_INVALID_STATE;
    }
    if (!done) done=xSemaphoreCreateBinaryStatic(&done_storage);
    if (!done) return ESP_ERR_NO_MEM;
    xSemaphoreTake(done,0);
    stop_requested.store(false);
    utc_sample_requested.store(false);
    cleanup_retry_needed=join_ack_received=false;
    std::strcpy(consumers[slot],consumer);
    {
        DataGuard guard;
        if (!guard.held) { consumers[slot][0]=0; return ESP_ERR_NO_MEM; }
        // Preserve the last valid position/time, but never treat it as current in a new session.
        const auto position=snapshot.position;
        const auto utc=snapshot.utc;
        const auto generation=snapshot.generation+1;
        snapshot=Snapshot{};
        snapshot.position=position; snapshot.utc=utc; invalidate_current();
        snapshot.generation=generation;
        snapshot.active_consumers=1;
        snapshot.state=State::starting;
    }
    if (xTaskCreatePinnedToCore(worker_main,"GPS",worker_stack,nullptr,worker_priority,&worker,worker_core)!=pdPASS) {
        consumers[slot][0]=0;
        { DataGuard guard; if (guard.held) {
            snapshot.state=State::off; snapshot.active_consumers=0; snapshot.last_error=ESP_ERR_NO_MEM;
        } }
        worker=nullptr;
        scheduler::wake();
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(tag,"First request: %s",consumer);
    scheduler::wake();
    return ESP_OK;
}

esp_err_t release(const char *consumer) {
    if (!valid_name(consumer)) return ESP_ERR_INVALID_ARG;
    LifeGuard lifecycle;
    if (!lifecycle.held) return ESP_ERR_NO_MEM;
    const int slot=find_consumer(consumer);
    if (slot<0 || !worker) return ESP_ERR_INVALID_STATE;
    {
        DataGuard guard;
        if (!guard.held) return ESP_ERR_NO_MEM;
        if (snapshot.active_consumers>1) {
            consumers[slot][0]=0;
            --snapshot.active_consumers;
            return ESP_OK;
        }
    }
    const auto err=stop_and_join();
    if (err!=ESP_OK) return err;
    consumers[slot][0]=0;
    {
        DataGuard guard;
        if (!guard.held) return ESP_ERR_NO_MEM;
        snapshot.active_consumers=0;
        snapshot.state=State::off;
        snapshot.configured=false;
        invalidate_current();
    }
    ESP_LOGI(tag,"Last release; stopped");
    scheduler::wake();
    return ESP_OK;
}

bool has_request(const char *consumer) {
    if (!valid_name(consumer)) return false;
    LifeGuard lifecycle;
    return lifecycle.held && find_consumer(consumer)>=0;
}

void request_utc_sample() { utc_sample_requested.store(true); }

Snapshot get_snapshot() {
    Snapshot result{};
    {
        DataGuard guard;
        if (!guard.held) { result.state=State::fault; result.last_error=ESP_ERR_NO_MEM; return result; }
        result=snapshot;
    }
    const auto now=esp_timer_get_time();
    if (now-result.position.received_at_us>=freshness_us) result.position.current=false;
    if (now-result.utc.received_at_us>=freshness_us) result.utc.current=false;
    if (!result.powered || !result.power_known || !result.configured ||
        (result.state!=State::acquiring && result.state!=State::running) ||
        result.satellites.received_at_us<0 || result.satellites.received_at_us>now ||
        now-result.satellites.received_at_us>=freshness_us) result.satellites=SatelliteStatus{};
    return result;
}
}
