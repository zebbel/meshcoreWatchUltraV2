#include "InfoScreen.h"
#include "TimeService.h"
#include "screens.h"
#include <cstdio>
#include <cstring>
#include <ctime>

namespace watch_ui::application {
    namespace {
        constexpr TimerId clock_timer = 1;

        void set_text(lv_obj_t *obj, const char *text){
            if (obj && std::strcmp(lv_label_get_text(obj), text) != 0) lv_label_set_text(obj, text);
        }

        // The EU switches at 01:00 UTC on the last Sunday of March/October.
        // Derive that Sunday from UTC's day/weekday; never change process TZ or RTC.
        bool is_cest(const std::tm &utc) {
            if (utc.tm_mon < 2 || utc.tm_mon > 9) return false;
            if (utc.tm_mon > 2 && utc.tm_mon < 9) return true;
            const int last_sunday = 31 - (utc.tm_wday + 31 - utc.tm_mday) % 7;
            const bool at_or_after = utc.tm_mday > last_sunday ||
                (utc.tm_mday == last_sunday && utc.tm_hour >= 1);
            return utc.tm_mon == 2 ? at_or_after : !at_or_after;
        }

        void refresh_clock(){
            uint32_t seconds = 0;
            if (services::time_service::read_utc(seconds) != ESP_OK) {
                set_text(objects.time_label_1, "--:--");
                return;
            }
            std::time_t time = static_cast<std::time_t>(seconds);
            std::tm utc{};
            if (!gmtime_r(&time, &utc)) { set_text(objects.time_label_1, "--:--"); return; }
            // No date is displayed, so only adjust the hour and retain UTC minutes.
            const unsigned hour = (utc.tm_hour + (is_cest(utc) ? 2 : 1)) % 24;
            char text[8]{};
            std::snprintf(text, sizeof(text), "%02u:%02u", hour, static_cast<unsigned>(utc.tm_min) % 60);
            set_text(objects.time_label_1, text);
        }
    }

    void InfoScreen::init() {
        subscribe(EventType::Overflow);
        // Only the clock belongs to Info; the shared status bar is global.
        subscribe(EventType::MeshCoreStateChanged);
        start_timer(clock_timer, 1000, true, TimerMode::ScreenVisible);
    }

    void InfoScreen::on_enter(){
        refresh_clock();
    }

    void InfoScreen::on_wake(){
        refresh_clock();
    }

    bool InfoScreen::on_event(const UIEvent &event) {
        switch (event.type()) {
            case EventType::Overflow:
            case EventType::MeshCoreStateChanged:
                refresh_clock();
                return true;
            default: return false;
        }
    }

    void InfoScreen::on_timer(TimerId id){
        if (id == clock_timer) refresh_clock();
    }
}
