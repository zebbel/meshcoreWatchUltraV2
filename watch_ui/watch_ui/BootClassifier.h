#pragma once
#include <stdint.h>
#include <limits>
namespace watch_ui::input_detail {
// Main-only. No invented initial edges or classifications on sequence gaps.
class BootClassifier {
    uint32_t presses=0, releases=0, threshold=0;
    bool known=false, pressed=false, tracking=false, sent=false;
    int64_t at=0;
public:
    enum class Result { None, Short, Long };
    template<class Key> Result sample(const Key &key, uint32_t ms, bool suspended, int64_t now) {
        Result result=Result::None;
        const bool same_config=ms==threshold;
        if (known && key.level_known && same_config && ms && !suspended) {
            const uint32_t dp=key.press_sequence-presses, dr=key.release_sequence-releases;
            if (!pressed && key.pressed && dp==1 && dr==0) {
                tracking=true; sent=false; at=key.observed_at_us;
            } else if (pressed && !key.pressed && dp==0 && dr==1) {
                if (tracking && !sent && key.observed_at_us>=at)
                    result=key.observed_at_us-at>=int64_t(ms)*1000?Result::Long:Result::Short;
                tracking=false;
            } else if (dp || dr || pressed!=key.pressed) tracking=false;
            if (tracking && key.pressed && !sent && now>=at+int64_t(ms)*1000) { sent=true; result=Result::Long; }
        } else tracking=false;
        known=key.level_known && !suspended; pressed=key.pressed; presses=key.press_sequence;
        releases=key.release_sequence; threshold=ms;
        return result;
    }
    int64_t deadline() const {
        return tracking && !sent ? at+int64_t(threshold)*1000 : std::numeric_limits<int64_t>::max();
    }
};
}
