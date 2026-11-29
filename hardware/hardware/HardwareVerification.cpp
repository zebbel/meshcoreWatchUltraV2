#include "PCF85063A.h"
#include "Scheduler.h"
#include "esp_log.h"

// Temporary RTC-only target verification. Delete this file and reconfigure
// before committing production firmware.
namespace hardware::verification {
    namespace {
        // Opt in only on a test watch: writes a known date to the RTC.
        constexpr bool rtc_write_test = false;
        constexpr uint32_t rtc_test_epoch = 1709251198U; // 2024-02-29 23:59:58 UTC
        int64_t next_rtc = 0, rtc_sample_us = 0;
        uint32_t rtc_sample = 0;
        bool rtc_sample_valid = false;
        void exercise_rtc(){
            auto err = rtc::init();
            if(err != ESP_OK){ ESP_LOGE("RTC_TEST", "Init failed: %s", esp_err_to_name(err)); return; }
            rtc::Status st{};
            err = rtc::get_status(st);
            if(err == ESP_OK) ESP_LOGI("RTC_TEST", "OS=%d STOP=%d calendar_valid=%d", st.oscillator_stopped, st.clock_stopped, st.calendar_valid);
            else ESP_LOGE("RTC_TEST", "Status failed: %s", esp_err_to_name(err));
            ESP_LOGI("RTC_TEST", "%s: invalid timestamp rejected", rtc::write_utc(0)==ESP_ERR_INVALID_ARG?"PASS":"FAIL");
            if(rtc_write_test){
                err=rtc::write_utc(rtc_test_epoch);
                ESP_LOGI("RTC_TEST", "%s: write/readback (%s)",err==ESP_OK?"PASS":"FAIL",esp_err_to_name(err));
            } else ESP_LOGI("RTC_TEST", "Write test disabled; existing calendar preserved");
            err=rtc::read_utc(rtc_sample);
            rtc_sample_valid=err==ESP_OK;
            rtc_sample_us=scheduler::now_us();
            if(rtc_sample_valid) ESP_LOGI("RTC_TEST", "Initial UTC %lu",(unsigned long)rtc_sample);
            else ESP_LOGW("RTC_TEST", "No valid UTC: %s",esp_err_to_name(err));
            err=rtc::shutdown();
            if(err==ESP_OK) err=rtc::init();
            ESP_LOGI("RTC_TEST", "%s: shutdown/reinit (%s)",err==ESP_OK?"PASS":"FAIL",esp_err_to_name(err));
            if(err==ESP_OK) next_rtc=scheduler::now_us()+5000000;
        }
        void poll_rtc(){
            if(!next_rtc) return;
            if(scheduler::now_us()>=next_rtc){
                uint32_t value=0;
                auto err=rtc::read_utc(value);
                auto now=scheduler::now_us();
                if(err==ESP_OK){
                    if(rtc_sample_valid){
                        const int64_t delta=int64_t(value)-rtc_sample;
                        const int64_t elapsed=(now-rtc_sample_us)/1000000;
                        ESP_LOGI("RTC_TEST", "%s: progression UTC=%lu delta=%lld elapsed=%lld", delta>0 && delta>=elapsed-2 && delta<=elapsed+2?"PASS":"FAIL",(unsigned long)value,(long long)delta,(long long)elapsed);
                    } else ESP_LOGI("RTC_TEST", "UTC=%lu",(unsigned long)value);
                    rtc_sample=value; rtc_sample_us=now; rtc_sample_valid=true;
                } else { ESP_LOGW("RTC_TEST", "Read unavailable: %s",esp_err_to_name(err)); rtc_sample_valid=false; }
                next_rtc=now+5000000;
            }
            scheduler::request_deadline(next_rtc);
        }
    }
    void loop(){
        static bool attempted = false;
        if(!attempted){
            attempted = true;
            exercise_rtc();
        }
        poll_rtc();
    }
}
