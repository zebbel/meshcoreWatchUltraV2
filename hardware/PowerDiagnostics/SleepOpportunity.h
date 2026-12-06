#pragma once
#include <stdint.h>
namespace hardware::power_diagnostics::detail {
    // Test A uses 100 Hz/3 idle ticks; Test B uses 100 Hz/2 idle ticks.
    // These are pre-overhead SDK opportunities, not actual sleep residency.
    struct SleepOpportunity {
        static constexpr unsigned bins = 9;
        uint64_t expected[bins]{}, skipped[bins]{};
        unsigned last = 0;
        bool pending = false;
        uint64_t exact20 = 0, near20 = 0, skipped_exact20 = 0, skipped_near20 = 0;
        bool last_exact20 = false, last_near20 = false;
        static constexpr unsigned bin(int64_t us){
            return us <= 0 ? 0 : us < 1000 ? 1 : us < 5000 ? 2 :
                   us < 10000 ? 3 : us < 20000 ? 4 : us < 30000 ? 5 :
                   us == 30000 ? 6 : us < 31000 ? 7 : 8;
        }
        void enter(int64_t us){
            last = bin(us); ++expected[last]; pending = true;
            last_exact20 = us == 20000; last_near20 = us > 20000 && us < 21000;
            if(last_exact20) ++exact20;
            if(last_near20) ++near20;
        }
        void exit(int64_t us){
            if(pending && us <= 0){
                ++skipped[last];
                if(last_exact20) ++skipped_exact20;
                if(last_near20) ++skipped_near20;
            }
            pending = false;
        }
    };
}
