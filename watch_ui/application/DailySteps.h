#pragma once

#include <stdint.h>
#include <array>

namespace watch_ui::application::daily_steps {
    constexpr uint8_t no_weekday = 7;

    struct DaySteps {
        uint32_t day = UINT32_MAX;
        uint32_t steps = 0;
        bool valid() const { return day != UINT32_MAX; }
        bool operator==(const DaySteps &) const = default;
    };

    struct History {
        std::array<DaySteps, 7> days{}; // Monday to Sunday
        uint32_t today_steps = 0;
        uint8_t today = no_weekday;
        bool operator==(const History &) const = default;
    };

    // WatchUI owner only. Reconcile cached sensor and local date; no hardware I/O.
    void update();
    // Reconcile before returning, including after a local date change.
    uint32_t get_steps();
    History get_history();
}
