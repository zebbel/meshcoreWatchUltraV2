#include "RadioAdapter.h"
#include "SX1262.h"
#include "esp_timer.h"
#include <cmath>
#include <cstring>

namespace meshcore {
    namespace rf = hardware::sx1262;
    namespace {
        // Matches the native driver's supported image-calibration ranges, not
        // a regional authorization. Application policy must restrict RF use.
        bool supported_frequency(uint32_t f){
            return (f >= 902000000 && f <= 928000000) || (f >= 863000000 && f <= 870000000) ||
                (f >= 779000000 && f <= 787000000) || (f >= 470000000 && f <= 510000000) ||
                (f >= 430000000 && f <= 440000000);
        }
        rf::Config native_config(const RadioConfig &c){
            rf::Config n{};
            n.frequency_hz = c.frequency_hz; n.bandwidth_hz = c.bandwidth_hz;
            n.spreading_factor = c.spreading_factor; n.coding_rate = c.coding_rate;
            n.tx_power_dbm = c.tx_power_dbm; n.preamble_symbols = RadioAdapter::preamble_for(c.spreading_factor);
            n.sync_word = 0x12; n.crc_enabled = true;
            return n;
        }
        constexpr int64_t clearance_us = 10000;
    }
    bool RadioAdapter::valid_config(const RadioConfig &c){
        return supported_frequency(c.frequency_hz) &&
            (c.bandwidth_hz == 62500 || c.bandwidth_hz == 125000 || c.bandwidth_hz == 250000 || c.bandwidth_hz == 500000) &&
            c.spreading_factor >= 7 && c.spreading_factor <= 12 && c.coding_rate >= 5 && c.coding_rate <= 8 &&
            c.tx_power_dbm >= -9 && c.tx_power_dbm <= 22;
    }
    uint32_t RadioAdapter::airtime_ms(const RadioConfig &c, int length){
        if(!valid_config(c) || length < 1 || length > MAX_TRANS_UNIT) return 0;
        const uint64_t chips = uint64_t{1} << c.spreading_factor;
        // Same >=16ms LDRO rule as the native driver; integer rational arithmetic.
        const int de = chips * 1000000 >= uint64_t(c.bandwidth_hz) * 16000 ? 1 : 0;
        const int denominator = 4 * (c.spreading_factor - 2 * de);
        const int numerator = 8 * length - 4 * c.spreading_factor + 28 + 16;
        const int blocks = numerator > 0 ? (numerator + denominator - 1) / denominator : 0;
        const uint64_t quarters = 4ULL * (preamble_for(c.spreading_factor) + 8 + blocks * c.coding_rate) + 17;
        const uint64_t divisor = 4ULL * c.bandwidth_hz;
        return static_cast<uint32_t>((quarters * chips * 1000 + divisor - 1) / divisor);
    }
    uint32_t RadioAdapter::getEstAirtimeFor(int length){
        return status_.profile_selected ? airtime_ms(status_.selected, length) : 0;
    }
    float RadioAdapter::packetScore(float snr, int length){
        constexpr float thresholds[] = {-7.5f,-10.0f,-12.5f,-15.0f,-17.5f,-20.0f};
        if(!status_.profile_selected || length < 1 || length > MAX_TRANS_UNIT || !std::isfinite(snr)) return 0;
        const float score = (snr - thresholds[status_.selected.spreading_factor - 7]) / 10.0f * (1.0f - length / 256.0f);
        return score < 0 ? 0 : score > 1 ? 1 : score;
    }
    void RadioAdapter::fail_radio(esp_err_t error){
        invalidate_cad();
        if(tx_active_) settle_tx(TxResult::failed);
        status_.last_error = error;
        status_.cleanup_error = rf::shutdown();
        status_.state = RadioState::fault; status_.available = false;
        status_.configured = false; status_.signal_valid = false;
    }
    esp_err_t RadioAdapter::apply(const RadioConfig &c){
        auto err = rf::configure(native_config(c));
        if(err == ESP_OK) err = rf::start_receive();
        if(err == ESP_OK){
            status_.selected = c; status_.applied = c; status_.profile_selected = true;
            status_.configured = true; status_.available = true; status_.state = RadioState::receiving;
            status_.preamble_symbols = preamble_for(c.spreading_factor); status_.signal_valid = false;
            status_.last_error = ESP_OK; status_.cleanup_error = ESP_OK;
        }
        return err;
    }
    esp_err_t RadioAdapter::configure(const RadioConfig &c){
        if(!valid_config(c)) return ESP_ERR_INVALID_ARG;
        if(tx_active_) return ESP_ERR_INVALID_STATE;
        invalidate_cad();
        if(status_.state == RadioState::off || status_.state == RadioState::fault){
            status_.selected = c; status_.profile_selected = true;
            return ESP_OK; // selected, not yet applied
        }
        const RadioConfig prior = status_.applied;
        const auto err = apply(c);
        if(err == ESP_OK) return ESP_OK;
        // Driver preserves latched RX on INVALID_STATE; do not throw it away.
        if(err == ESP_ERR_INVALID_STATE && rf::get_state() == rf::State::receiving){ status_.last_error = err; return err; }
        fail_radio(err);
        // One explicit rollback, only if shutdown succeeded. Never loop on fault.
        if(status_.cleanup_error == ESP_OK){
            status_.selected = prior;
            const auto rollback = start();
            if(rollback == ESP_OK) status_.last_error = err;
        }
        return err;
    }
    esp_err_t RadioAdapter::start(){
        if(isInRecvMode()) return ESP_OK;
        if(tx_active_ || !status_.profile_selected) return ESP_ERR_INVALID_STATE;
        invalidate_cad();
        if(status_.state == RadioState::fault){
            const auto err = rf::shutdown();
            status_.cleanup_error = err;
            if(err != ESP_OK){ status_.last_error = err; return err; }
        }
        auto err = rf::init(); // default notification index belongs to the owner
        if(err == ESP_OK) err = apply(status_.selected);
        if(err != ESP_OK) fail_radio(err);
        return err;
    }
    esp_err_t RadioAdapter::stop(){
        invalidate_cad();
        if(tx_active_){
            poll_tx();
            const auto result = tx_result_ == TxResult::pending ? TxResult::aborted : tx_result_;
            settle_tx(result); // shutdown terminates RF, even on SPI failure
        }
        const auto err = rf::shutdown();
        status_.available = false; status_.configured = false; status_.signal_valid = false;
        status_.state = err == ESP_OK ? RadioState::off : RadioState::fault;
        status_.last_error = err; status_.cleanup_error = err;
        return err;
    }
    esp_err_t RadioAdapter::restart(){
        const auto err = stop();
        return err == ESP_OK ? start() : err;
    }
    void RadioAdapter::begin(){ (void)start(); }
    bool RadioAdapter::isInRecvMode() const{
        return !tx_active_ && status_.configured && rf::get_state() == rf::State::receiving;
    }
    bool RadioAdapter::irq_pending() const{ return status_.available && rf::irq_pending(); }
    int64_t RadioAdapter::deadline_us() const{ return tx_active_ ? rf::transmit_deadline_us() : -1; }
    int RadioAdapter::recvRaw(uint8_t *bytes, int size){
        if(!bytes || size <= 0 || !isInRecvMode() || !irq_pending()) return 0;
        invalidate_cad();
        rf::Packet packet{}; bool available = false;
        const auto err = rf::poll_receive(packet, available);
        if(err != ESP_OK){
            ++status_.receive_errors; status_.last_error = err;
            if(rf::get_state() != rf::State::receiving) fail_radio(err);
            return 0;
        }
        if(!available) return 0;
        ++status_.packets_received;
        status_.rx_airtime_ms += airtime_ms(status_.applied,packet.length);
        status_.last_rssi_dbm = packet.rssi_dbm; status_.last_snr_db = packet.snr_db;
        status_.signal_valid = true;
        if(packet.length > size){ ++status_.receive_errors; status_.last_error = ESP_ERR_INVALID_SIZE; return 0; }
        memcpy(bytes, packet.data, packet.length);
        return packet.length;
    }
    bool RadioAdapter::scan_clear(){
        cad_checked_ = true; cad_clear_ = false;
        if(isInRecvMode() && !irq_pending()){
            bool busy = true;
            ++status_.cad_scans;
            const auto err = rf::channel_busy(busy);
            if(err != ESP_OK){
                ++status_.cad_errors; status_.last_error = err;
                if(rf::get_state() != rf::State::receiving) fail_radio(err);
            }else if(busy || irq_pending()) ++status_.cad_busy;
            else cad_clear_ = true;
        }
        cad_at_us_ = esp_timer_get_time();
        return cad_clear_;
    }
    void RadioAdapter::setCADEnabled(bool enabled){ cad_enabled_ = enabled; invalidate_cad(); }
    bool RadioAdapter::isReceiving(){
        if(!isInRecvMode() || irq_pending()) return true;
        // Upstream may disable preflight scanning. Final TX gate still requires CAD.
        // No claim of reliable mid-packet detection from CAD alone.
        return cad_enabled_ && !scan_clear();
    }
    bool RadioAdapter::startSendRaw(const uint8_t *bytes, int length){
        const uint32_t airtime = getEstAirtimeFor(length);
        if(!airtime) return false;
        const uint32_t timeout = (airtime * 3 + 1) / 2 + 20;
        if(!bytes || length < 1 || length > MAX_TRANS_UNIT || !timeout || timeout > 60000 || !isInRecvMode()) return false;
        const bool fresh = cad_checked_ && esp_timer_get_time() - cad_at_us_ <= clearance_us;
        const bool clear = fresh ? cad_clear_ : scan_clear();
        invalidate_cad();
        if(!clear || irq_pending() || !isInRecvMode()) return false;
        const auto err = rf::start_transmit(bytes, static_cast<size_t>(length), timeout);
        if(err != ESP_OK){
            ++status_.transmit_errors; status_.last_error = err; status_.last_tx_result = TxResult::failed;
            if(rf::get_state() != rf::State::receiving) fail_radio(err);
            return false;
        }
        tx_active_ = true; tx_result_ = TxResult::pending;pending_airtime_ms_=airtime;
        status_.last_tx_result = TxResult::pending; status_.state = RadioState::transmitting;
        return true;
    }
    void RadioAdapter::poll_tx(){
        if(!tx_active_ || tx_result_ != TxResult::pending) return;
        const auto deadline = deadline_us();
        if(!irq_pending() && (deadline < 0 || esp_timer_get_time() < deadline)) return;
        bool completed = false;
        const auto err = rf::poll_transmit(completed);
        if(err != ESP_OK || completed){
            tx_result_ = err == ESP_OK ? TxResult::success : err == ESP_ERR_TIMEOUT ? TxResult::timeout : TxResult::failed;
            if(err != ESP_OK) status_.last_error = err;
            // Retain outcome until the dispatcher/owner calls onSendFinished.
            status_.last_tx_result = tx_result_;
        }
    }
    bool RadioAdapter::isSendComplete(){ poll_tx(); return tx_active_ && tx_result_ == TxResult::success; }
    void RadioAdapter::settle_tx(TxResult result){
        if(!tx_active_) return;
        if(result == TxResult::success){++status_.packets_transmitted;status_.tx_airtime_ms+=pending_airtime_ms_;}
        else if(result == TxResult::aborted) ++status_.transmit_aborted;
        else { ++status_.transmit_errors; if(result == TxResult::timeout) ++status_.transmit_timeouts; }
        status_.last_tx_result = result; tx_active_ = false; tx_result_ = TxResult::none;pending_airtime_ms_=0;
    }
    void RadioAdapter::onSendFinished(){
        if(!tx_active_) return;
        poll_tx();
        const bool terminal = tx_result_ != TxResult::pending;
        const auto result = terminal ? tx_result_ : TxResult::aborted;
        const auto err = terminal ? rf::finish_transmit() : rf::abort_transmit();
        settle_tx(result); invalidate_cad();
        if(err != ESP_OK) fail_radio(err);
        else status_.state = RadioState::receiving;
    }
    void RadioAdapter::loop(){ invalidate_cad(); poll_tx(); }
}
