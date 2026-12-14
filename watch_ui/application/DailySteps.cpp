#include "DailySteps.h"
#include "LocalTime.h"
#include "BHI260AP.h"

namespace watch_ui::application::daily_steps {
    namespace {
        uint32_t steps = 0;
        uint32_t last_steps = 0;
        uint32_t last_epoch = 0;
        uint32_t last_generation = 0;
        uint32_t current_day = 0;
        bool have_baseline = false;
    }

    void update(){
        std::tm local{};
        if(local_time::read(local)){
            const uint32_t day = static_cast<uint32_t>(local.tm_year * 366 + local.tm_yday + 1);
            if(current_day && day != current_day){
                steps = 0;
                have_baseline = false;
            }
            current_day = day;
        }

        const auto motion = hardware::bhi260ap::get_status();
        if(!motion.steps_valid) return;

        // The first valid observation is the baseline. Do not subtract across
        // a restarted sensor, a new counter epoch or a decreasing raw count.
        if(have_baseline && motion.generation == last_generation && motion.step_epoch == last_epoch && motion.steps >= last_steps){
            const uint32_t delta = motion.steps - last_steps;
            steps += delta > UINT32_MAX - steps ? UINT32_MAX - steps : delta;
        }
        last_steps = motion.steps;
        last_epoch = motion.step_epoch;
        last_generation = motion.generation;
        have_baseline = true;
    }

    uint32_t get_steps(){
        update();
        return steps;
    }
}
