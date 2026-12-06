#pragma once
#include <stdint.h>
namespace hardware::axp2101::detail {
    // Bounded transition follow-up, relative to the most recent USB/VBUS hint.
    // Never impose a short deadline once stable or the four attempts expire.
    struct PowerRefresh {
        static constexpr int64_t spacing_us = 250000;
        static constexpr unsigned max_attempts = 4;
        unsigned remaining = 0;
        bool expect_connected = false;
        int64_t due_us = 0;
        void begin(int64_t now, bool connected){
            remaining = max_attempts; expect_connected = connected; due_us = now + spacing_us;
        }
        bool due(int64_t now) const { return remaining && now >= due_us; }
        void observe(int64_t now, bool valid, bool charger, bool guard, bool followup){
            if(!remaining) return;
            if(valid && (expect_connected ? charger : (!charger && !guard))){ remaining = 0; return; }
            if(followup){ --remaining; due_us = now + spacing_us; }
        }
    };
}
