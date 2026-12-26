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
        uint8_t weekday = no_weekday;
        std::array<DaySteps, 7> history{};
        bool have_baseline = false;
    }

    void update(){
        std::tm local{};
        uint32_t day = 0;
        if(local_time::read(local, &day)){
            if(weekday != no_weekday && day != current_day){
                if(day < current_day) history = {};
                else{
                    for(auto &entry : history){
                        if(entry.valid() && day - entry.day >= history.size()) entry = {};
                    }
                }
                steps = 0;
                have_baseline = false;
            }
            current_day = day;
            weekday = static_cast<uint8_t>((local.tm_wday + 6) % 7);
        }

        const auto motion = hardware::bhi260ap::get_status();
        if(motion.steps_valid){
            // Do not subtract across a restarted sensor, a new epoch or a decreasing count.
            if(have_baseline && motion.generation == last_generation && motion.step_epoch == last_epoch && motion.steps >= last_steps){
                const uint32_t delta = motion.steps - last_steps;
                steps += delta > UINT32_MAX - steps ? UINT32_MAX - steps : delta;
            }
            last_steps = motion.steps;
            last_epoch = motion.step_epoch;
            last_generation = motion.generation;
            have_baseline = true;
        }

        if(weekday != no_weekday && have_baseline) history[weekday] = {current_day, steps};
    }

    uint32_t get_steps(){
        update();
        return steps;
    }

    History get_history(){
        update();
        return {history, steps, weekday};
    }
}
