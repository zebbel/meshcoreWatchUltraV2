#include "SX1262.h"
#include "Scheduler.h"
#include "EventBus.h"
#include "esp_log.h"

// Temporary receive-only verification. Delete this file and reconfigure after use.
// Match the settings of a nearby MeshCore node. Defaults below are the original
// firmware's Settings.h profile; edit them if your network uses another profile.
// No packets are transmitted. Main temporarily owns the radio.
namespace hardware::verification {
    namespace {
        void power_key(const events::PowerKeyShortPressed &){ ESP_LOGI("SX1262_TEST", "Regression event: PowerKeyShortPressed"); }
    }
    void loop(){
        static bool attempted = false;
        static bool active = false;
        static int64_t next_report = 0;
        if(!attempted){
            attempted = true;
            if(events::subscribe<events::PowerKeyShortPressed>(power_key) == events::invalid_subscription) ESP_LOGW("SX1262_TEST", "POWER-key subscription failed");
            sx1262::Config config{};
            config.frequency_hz = 869618000;
            config.bandwidth_hz = 62500;
            config.spreading_factor = 8;
            config.coding_rate = 8;
            auto err = sx1262::init(scheduler::wake_from_isr);
            if(err == ESP_OK) err = sx1262::configure(config);
            if(err == ESP_OK) err = sx1262::start_receive();
            if(err != ESP_OK){
                ESP_LOGE("SX1262_TEST", "Startup failed: %s", esp_err_to_name(err));
                const auto cleanup = sx1262::shutdown();
                if(cleanup != ESP_OK) ESP_LOGE("SX1262_TEST", "Shutdown failed: %s", esp_err_to_name(cleanup));
                return;
            }
            active = true;
            ESP_LOGI("SX1262_TEST", "Receive only: 869.618 MHz, BW 62.5 kHz, SF8, CR 4/8");
        }
        if(!active) return;
        sx1262::Packet packet{};
        bool available = false;
        auto err = sx1262::poll_receive(packet, available);
        if(available) ESP_LOGI("SX1262_TEST", "RX packet: %u bytes, RSSI %.1f dBm, SNR %.2f dB", packet.length, packet.rssi_dbm, packet.snr_db);
        if(err != ESP_OK) ESP_LOGW("SX1262_TEST", "RX result: %s", esp_err_to_name(err));
        if(sx1262::get_state() == sx1262::State::fault){
            active = false;
            const auto cleanup = sx1262::shutdown();
            if(cleanup != ESP_OK) ESP_LOGE("SX1262_TEST", "Shutdown failed: %s", esp_err_to_name(cleanup));
            return;
        }
        const auto now = scheduler::now_us();
        if(now >= next_report){
            sx1262::Status status{};
            err = sx1262::read_status(status);
            if(err == ESP_OK) ESP_LOGI("SX1262_TEST", "State: RECEIVING, raw 0x%02X, mode 0x%02X, command 0x%02X, device errors 0x%04X, BUSY %s, DIO1 %s", status.raw, status.mode, status.command_status, status.device_errors, status.busy ? "HIGH" : "LOW", status.dio1 ? "HIGH" : "LOW");
            else ESP_LOGW("SX1262_TEST", "Status failed: %s", esp_err_to_name(err));
            if(sx1262::get_state() == sx1262::State::fault){
                active = false;
                const auto cleanup = sx1262::shutdown();
                if(cleanup != ESP_OK) ESP_LOGE("SX1262_TEST", "Shutdown failed: %s", esp_err_to_name(cleanup));
                return;
            }
            next_report = scheduler::now_us() + 10000000;
        }
        scheduler::request_deadline(next_report);
        if(sx1262::irq_pending()) scheduler::wake();
    }
}
