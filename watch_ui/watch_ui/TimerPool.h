#pragma once

#include "Timer.h"
#include <array>
#include <limits>

// Private, single-owner scheduler. Owner instances have static lifetime;
// screen registration/visibility will be wired into this in Stage 8.4.
namespace watch_ui::timer_detail {
    constexpr int64_t never = std::numeric_limits<int64_t>::max();
    struct Owner {
        void (*callback)(void *, TimerId);
        void *context;
        bool screen;
    };
    struct Expiration {
        const Owner *owner = nullptr;
        TimerId id = 0;
    };

    class Pool {
        struct Slot {
            const Owner *owner = nullptr;
            int64_t deadline = never;
            uint32_t interval_ms = 0;
            TimerId id = 0;
            TimerMode mode = TimerMode::DisplayAwake;
            bool repeat = false;
        };
        std::array<Slot, timer::capacity> slots_{};
        static_assert(timer::capacity == 32);
        uint32_t due_ = 0;
        bool awake_ = false, suspended_ = false;
        const Owner *visible_ = nullptr;

        static constexpr uint32_t bit(size_t i) { return uint32_t{1} << i; }
        static bool valid(TimerMode m) {
            return m == TimerMode::Always || m == TimerMode::DisplayAwake || m == TimerMode::ScreenVisible;
        }
        bool eligible(const Slot &s) const {
            if (!s.owner || suspended_) return false;
            switch (s.mode) {
                case TimerMode::Always: return true;
                case TimerMode::DisplayAwake: return awake_;
                case TimerMode::ScreenVisible: return awake_ && s.owner == visible_;
            }
            return false;
        }
        static int64_t after(int64_t now, uint32_t ms) {
            const int64_t delta = static_cast<int64_t>(ms) * 1000;
            // Reserve the sentinel; avoid signed overflow even in host tests.
            return now >= never - delta ? never - 1 : now + delta;
        }
        size_t find(const Owner &owner, TimerId id) const {
            for (size_t i = 0; i < slots_.size(); ++i)
                if (slots_[i].owner == &owner && slots_[i].id == id) return i;
            return slots_.size();
        }
        void arm(size_t i, int64_t now) {
            auto &s = slots_[i];
            due_ &= ~bit(i); // a callback's replacement/restart invalidates captured work
            s.deadline = eligible(s) ? after(now, s.interval_ms) : never;
        }
    public:
        esp_err_t start(const Owner &owner, TimerId id, uint32_t ms, bool repeat,
                        TimerMode mode, int64_t now) {
            if (!owner.callback || !ms || !valid(mode) ||
                (mode == TimerMode::ScreenVisible && !owner.screen)) return ESP_ERR_INVALID_ARG;
            size_t i = find(owner, id);
            if (i == slots_.size()) {
                for (i = 0; i < slots_.size() && slots_[i].owner; ++i) {}
                if (i == slots_.size()) return ESP_ERR_NO_MEM;
            }
            slots_[i] = Slot{&owner, never, ms, id, mode, repeat};
            arm(i, now);
            return ESP_OK;
        }
        esp_err_t stop(const Owner &owner, TimerId id) {
            const size_t i = find(owner, id);
            if (i == slots_.size()) return ESP_ERR_NOT_FOUND;
            slots_[i] = {};
            due_ &= ~bit(i);
            return ESP_OK;
        }
        esp_err_t restart(const Owner &owner, TimerId id, int64_t now) {
            const size_t i = find(owner, id);
            if (i == slots_.size()) return ESP_ERR_NOT_FOUND;
            arm(i, now);
            return ESP_OK;
        }
        bool is_running(const Owner &owner, TimerId id) const { return find(owner, id) != slots_.size(); }

        void set_context(bool awake, const Owner *visible, bool suspended, int64_t now) {
            awake_ = awake;
            visible_ = visible;
            suspended_ = suspended;
            for (size_t i = 0; i < slots_.size(); ++i) {
                auto &s = slots_[i];
                if (!eligible(s)) {
                    s.deadline = never;
                    due_ &= ~bit(i);
                } else if (s.deadline == never) arm(i, now);
            }
        }
        int64_t next_deadline() const {
            int64_t next = never;
            for (const auto &s : slots_) if (s.deadline < next) next = s.deadline;
            return next;
        }
        // Capture at most one expiration per slot at the pass boundary.
        // Changes to a slot clear its bit; newly due work waits for next pass.
        void begin_dispatch(int64_t now) {
            due_ = 0;
            for (size_t i = 0; i < slots_.size(); ++i)
                if (eligible(slots_[i]) && slots_[i].deadline != never && slots_[i].deadline <= now)
                    due_ |= bit(i);
        }
        bool pop_due(int64_t now, Expiration &out) {
            for (size_t i = 0; i < slots_.size(); ++i) {
                if (!(due_ & bit(i))) continue;
                due_ &= ~bit(i);
                auto &s = slots_[i];
                if (!eligible(s) || s.deadline == never || s.deadline > now) continue;
                out = {s.owner, s.id};
                // No catch-up. Free one-shots before callbacks, advance repeats
                // from delivery time, not the old (possibly long missed) deadline.
                if (s.repeat) s.deadline = after(now, s.interval_ms);
                else s = {};
                return true;
            }
            return false;
        }
    };
}
