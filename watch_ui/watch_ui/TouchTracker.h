#pragma once
#include <stdint.h>
namespace watch_ui::input_detail {
// Reports are primary-contact snapshots, not physical edge history. A gap or
// invalid sample cannot reconstruct a complete contact; block until release.
class TouchTracker {
    bool seeded=false, held=false, blocked=false;
    uint32_t seq=0;
    uint16_t x=0,y=0;
public:
    enum class Change { None, Press, Move, Release, Cancel, Discontinuity };
    void seed(bool pressed, uint32_t sequence) {
        seeded=true; held=false; blocked=pressed; seq=sequence;
    }
    bool active() const { return held; }
    uint32_t sequence() const { return seq; }
    uint16_t last_x() const { return x; }
    uint16_t last_y() const { return y; }
    // Block until an observed release; retains last coordinates for cancellation.
    bool cancel() { const bool was=held; held=false; blocked=blocked || was; return was; }
    Change sample(bool valid, bool pressed, uint32_t sequence, uint16_t px, uint16_t py) {
        if (!seeded) { seed(pressed,sequence); return Change::None; }
        if (!valid) { const bool was=cancel(); blocked=true; seq=sequence; return was?Change::Cancel:Change::Discontinuity; }
        if (blocked) { seq=sequence; if (!pressed) blocked=false; return Change::None; }
        const uint32_t delta=sequence-seq;
        if ((held && delta) || (!held && ((pressed && delta!=1) || (!pressed && delta)))) {
            const bool was=held; held=false; blocked=pressed; seq=sequence;
            return was?Change::Cancel:Change::Discontinuity;
        }
        if (!held && pressed) { seq=sequence; held=true; x=px; y=py; return Change::Press; }
        if (held && !pressed) { held=false; return Change::Release; } // release uses last known point
        if (held && (x!=px || y!=py)) { x=px; y=py; return Change::Move; }
        return Change::None;
    }
};
}
