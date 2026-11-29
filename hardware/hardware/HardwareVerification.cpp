#include "meshcore.h"
#include "Scheduler.h"
#include "Startup.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

// Stage 4.2 cleanup: public status only. The original 16 instrumented checks
// passed on target; this is a startup regression, not a repeat of those checks.
// Move this source out of the component and reconfigure to omit verification.
// Main never waits synchronously for the worker. Worker readiness wakes Main;
// a single absolute timeout covers failure or an unaccepted ready notification.
namespace hardware::verification {
    namespace {
        constexpr char tag[] = "MESH_TEST";
        constexpr int64_t timeout_us = 5000000;
        int64_t deadline = 0;
        bool finished = false;
        unsigned passed = 0, failed = 0;

        void check(bool result, const char *name){
            if(result){ ++passed; ESP_LOGI(tag, "PASS: %s", name); }
            else { ++failed; ESP_LOGE(tag, "FAIL: %s", name); }
        }
    }

    void loop(){
        if(finished || !startup::is_ready()) return;
        const auto now = scheduler::now_us();
        if(deadline == 0){
            deadline = now + timeout_us;
            ESP_LOGI(tag, "MeshCore 4.2 cleanup startup verification");
        }
        const auto s = meshcore::get_status();
        // State::ready becomes visible before publication completes. Wait for
        // the worker's explicit wake or the timeout; no fixed polling interval.
        if(s.state != meshcore::State::fault &&
            !(s.state == meshcore::State::ready && s.ready_event_queued) && now < deadline){
            scheduler::request_deadline(deadline);
            return;
        }
        check(s.state == meshcore::State::ready && meshcore::is_ready(), "worker infrastructure ready");
        check(s.last_error == ESP_OK, "no worker initialization error");
        check(s.ready_event_queued, "MeshCoreReady publication accepted");
        check(s.commands_pending == 0 && s.commands_accepted == 0 &&
            s.commands_processed == 0 && s.commands_rejected == 0, "no commands submitted or pending");
        check(s.stack_high_watermark_bytes >= 4096, "at least 4096 bytes of worker stack remain");
        ESP_LOGI(tag, "Commands accepted=%lu processed=%lu rejected=%lu pending=%u; stack minimum free=%lu bytes; internal heap free=%u",
            static_cast<unsigned long>(s.commands_accepted), static_cast<unsigned long>(s.commands_processed),
            static_cast<unsigned long>(s.commands_rejected), static_cast<unsigned>(s.commands_pending),
            static_cast<unsigned long>(s.stack_high_watermark_bytes), static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
        ESP_LOGI(tag, "FINISHED: passed=%u failed=%u", passed, failed);
        finished = true; // No more deadlines, events or output.
    }
}
