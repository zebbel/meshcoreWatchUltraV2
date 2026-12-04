#pragma once
#include "Input.h"
#include "UIEvents.h"
#include <algorithm>
#include <limits>

namespace watch_ui::input_detail {
constexpr int64_t never = std::numeric_limits<int64_t>::max();
// Owner-only bounded gesture state. Sink returns true to consume a gesture.
// A delayed single tap is observational: it has no live contact to capture.
class Recognizer {
    input::GestureSettings cfg{};
    bool held = false, moved = false, long_sent = false, pending = false;
    uint16_t sx = 0, sy = 0, x = 0, y = 0, tx = 0, ty = 0;
    int64_t start = 0, tap_due = never;
    static int distance(uint16_t a, uint16_t b) { return a > b ? a-b : b-a; }
    bool near(uint16_t a, uint16_t b, uint16_t c, uint16_t d) const {
        return std::max(distance(a,c), distance(b,d)) <= cfg.tap_tolerance_px;
    }
public:
    static bool valid(const input::GestureSettings &s) {
        return s.long_press_ms && s.double_tap_ms && s.swipe_distance_px &&
               s.swipe_distance_px > s.tap_tolerance_px;
    }
    const input::GestureSettings &settings() const { return cfg; }
    void cancel() { held = pending = moved = long_sent = false; tap_due = never; }
    void configure(const input::GestureSettings &s) { cancel(); cfg = s; }
    int64_t deadline() const {
        const auto long_due = held && !moved && !long_sent && cfg.long_press ? start + int64_t(cfg.long_press_ms)*1000 : never;
        return std::min(long_due, pending && cfg.tap ? tap_due : never);
    }
    template<class Sink> bool advance(int64_t at, Sink &&sink) {
        if (pending && at >= tap_due) {
            pending = false; tap_due = never;
            if (cfg.tap) sink(event::Tap{tx,ty}); // never capture a different contact
        }
        if (held && !moved && !long_sent && cfg.long_press && at >= start + int64_t(cfg.long_press_ms)*1000) {
            long_sent = true;
            return sink(event::LongPress{x,y});
        }
        return false;
    }
    template<class Sink> void press(uint16_t px, uint16_t py, int64_t at, Sink &&sink) {
        advance(at, sink);
        if (pending && !near(px,py,tx,ty)) {
            pending = false; tap_due = never;
            if (cfg.tap) sink(event::Tap{tx,ty});
        }
        held = true; moved = long_sent = false; sx=x=px; sy=y=py; start=at;
    }
    void move(uint16_t px, uint16_t py) {
        if (!held) return;
        x=px; y=py;
        if (!near(x,y,sx,sy)) moved=true;
    }
    template<class Sink> bool release(uint16_t px, uint16_t py, int64_t at, Sink &&sink) {
        if (!held) return false;
        move(px,py);
        bool consume = advance(at,sink);
        held=false;
        if (long_sent) return consume;
        const int dx=int(x)-int(sx), dy=int(y)-int(sy);
        const int ax=distance(x,sx), ay=distance(y,sy);
        if (cfg.swipe && std::max(ax,ay) >= cfg.swipe_distance_px) {
            const auto dir = ax>=ay ? (dx<0?event::SwipeDirection::Left:event::SwipeDirection::Right) :
                (dy<0?event::SwipeDirection::Up:event::SwipeDirection::Down);
            return sink(event::Swipe{sx,sy,x,y,dir}) || consume;
        }
        // A long stationary hold is not a tap even if long recognition disabled.
        if (moved || at-start >= int64_t(cfg.long_press_ms)*1000 || (!cfg.tap && !cfg.double_tap)) return consume;
        if (!cfg.double_tap) return sink(event::Tap{x,y}) || consume;
        if (pending && near(x,y,tx,ty)) {
            pending=false; tap_due=never;
            return sink(event::DoubleTap{x,y}) || consume;
        }
        if (pending && cfg.tap) sink(event::Tap{tx,ty});
        tx=x; ty=y; pending=true; tap_due=at+int64_t(cfg.double_tap_ms)*1000;
        return consume;
    }
};
}
