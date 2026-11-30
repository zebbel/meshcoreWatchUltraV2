#pragma once
#include "RadioConfig.h"
#include <Dispatcher.h>

namespace meshcore {
    // Owner task only. No mutex, no EventBus, no dependency on the coordinator.
    class RadioAdapter final : public mesh::Radio {
    public:
        esp_err_t configure(const RadioConfig &config);
        esp_err_t start();
        esp_err_t stop();
        esp_err_t restart();
        RadioStatus status() const { return status_; }
        static bool valid_config(const RadioConfig &config);
        static uint32_t airtime_ms(const RadioConfig &config, int length);
        static uint16_t preamble_for(uint8_t sf){ return sf <= 8 ? 32 : 16; }
        bool irq_pending() const;
        int64_t deadline_us() const;
        bool tx_terminal() const { return tx_active_ && tx_result_ != TxResult::pending; }
        void begin() override;
        int recvRaw(uint8_t *bytes, int size) override;
        uint32_t getEstAirtimeFor(int length) override;
        float packetScore(float snr, int length) override;
        bool startSendRaw(const uint8_t *bytes, int length) override;
        bool isSendComplete() override;
        void onSendFinished() override;
        void loop() override;
        bool isInRecvMode() const override;
        bool isReceiving() override;
        float getLastRSSI() const override { return status_.last_rssi_dbm; }
        float getLastSNR() const override { return status_.last_snr_db; }
        void setCADEnabled(bool enabled) override;
        // No noise-floor/AGC capability in the current native driver.
    private:
        RadioStatus status_{};
        bool tx_active_ = false, cad_enabled_ = true;
        bool cad_checked_ = false, cad_clear_ = false;
        int64_t cad_at_us_ = 0;
        TxResult tx_result_ = TxResult::none;
        uint32_t pending_airtime_ms_ = 0;
        void invalidate_cad(){ cad_checked_ = false; }
        bool scan_clear();
        void poll_tx();
        void fail_radio(esp_err_t error);
        void settle_tx(TxResult result);
        esp_err_t apply(const RadioConfig &config);
    };
}
