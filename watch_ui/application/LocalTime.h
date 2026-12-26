#pragma once

#include "TimeService.h"
#include <ctime>

namespace watch_ui::application::local_time {
    // German local time: CET/CEST. Do not modify the system clock or process TZ.
    inline bool is_cest(const std::tm &utc){
        if(utc.tm_mon < 2 || utc.tm_mon > 9) return false;
        if(utc.tm_mon > 2 && utc.tm_mon < 9) return true;
        const int last_sunday = 31 - (utc.tm_wday + 31 - utc.tm_mday) % 7;
        const bool at_or_after = utc.tm_mday > last_sunday ||
            (utc.tm_mday == last_sunday && utc.tm_hour >= 1);
        return utc.tm_mon == 2 ? at_or_after : !at_or_after;
    }

    inline bool read(std::tm &local, uint32_t *day = nullptr){
        uint32_t seconds = 0;
        if(services::time_service::read_utc(seconds) != ESP_OK) return false;
        std::time_t time = static_cast<std::time_t>(seconds);
        std::tm utc{};
        if(!gmtime_r(&time, &utc)) return false;
        const uint64_t local_seconds = static_cast<uint64_t>(seconds) + (is_cest(utc) ? 7200 : 3600);
        time = static_cast<std::time_t>(local_seconds);
        if(!gmtime_r(&time, &local)) return false;
        if(day) *day = static_cast<uint32_t>(local_seconds / 86400);
        return true;
    }
}
