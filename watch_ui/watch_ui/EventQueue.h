#pragma once
#include "UIEvents.h"
#include <array>

// Internal fixed-size queue. Caller serializes access; no task, locks, I/O,
// allocation or callbacks here. Separate FIFO and latest-value status slots.
namespace watch_ui::event_bridge {
class Queue {
    using Stats = events::Stats;
    static constexpr int status_index(EventType type) {
        switch (type) {
        case EventType::MessageInboxChanged: return 0;
        case EventType::MeshCoreStateChanged: return 1;
        case EventType::MeshCoreDataChanged: return 2;
        case EventType::GpsStatusChanged: return 3;
        case EventType::MotionStatusChanged: return 4;
        case EventType::BatteryStatusChanged: return 5;
        case EventType::MotionOrientationChanged: return 6;
        case EventType::PowerStatusChanged: return 7;
        case EventType::DisplayStatusChanged: return 8;
        default: return -1;
        }
    }
    static constexpr uint64_t bit(EventType type) {
        return valid(type) ? uint64_t{1} << static_cast<unsigned>(type) : 0;
    }
    std::array<UIEvent, events::queue_capacity> fifo{};
    std::array<UIEvent, events::status_capacity> statuses{};
    size_t head = 0, next_status = 0;
    uint16_t status_mask = 0;
    uint64_t subscriptions = 0;
    bool prefer_status = false;
    Stats counters{};
    void loss() {
        if (subscribed(EventType::Overflow)) counters.reconciliation_pending = true;
    }
    void clear_pending() {
        counters.pending = counters.status_pending = 0;
        head = 0;
        status_mask = 0;
    }
public:
    static constexpr bool valid(EventType type) {
        return static_cast<unsigned>(type) < static_cast<unsigned>(EventType::Count);
    }
    bool subscribed(EventType type) const { return (subscriptions & bit(type)) != 0; }
    bool has_work() const {
        return !counters.suspended && (counters.pending || counters.status_pending || counters.reconciliation_pending);
    }
    Stats stats() const { return counters; }
    void set_observer_installed(bool installed) { counters.core_observer_installed = installed; }
    void subscribe(EventType type) { subscriptions |= bit(type); }
    void unsubscribe(EventType type) {
        if (!subscribed(type)) return;
        subscriptions &= ~bit(type);
        if (type == EventType::Overflow) counters.reconciliation_pending = false;
        const int index = status_index(type);
        if (index >= 0) {
            const auto mask = uint16_t(1U << index);
            if (status_mask & mask) {
                status_mask &= ~mask;
                --counters.status_pending;
                ++counters.discarded_unsubscribed;
            }
            return;
        }
        // Compact in logical FIFO order. No old events after unsubscribe/resubscribe.
        size_t kept = 0;
        for (size_t i = 0; i < counters.pending; ++i) {
            const auto &item = fifo[(head + i) % fifo.size()];
            if (item.type() == type) ++counters.discarded_unsubscribed;
            else { fifo[(head + kept) % fifo.size()] = item; ++kept; }
        }
        counters.pending = kept;
    }
    void push(const UIEvent &item) {
        const auto type = item.type();
        if (!subscribed(type) || type == EventType::Overflow) return;
        if (counters.suspended) { ++counters.discarded_shutdown; loss(); return; }
        const int index = status_index(type);
        if (index >= 0) {
            const auto mask = uint16_t(1U << index);
            if (status_mask & mask) ++counters.coalesced;
            else { status_mask |= mask; ++counters.status_pending; }
            statuses[index] = item;
            ++counters.accepted;
            return;
        }
        if (counters.pending == fifo.size()) { ++counters.dropped_full; loss(); return; }
        fifo[(head + counters.pending) % fifo.size()] = item;
        ++counters.accepted;
        ++counters.pending;
        if (counters.pending > counters.high_watermark) counters.high_watermark = counters.pending;
    }
    void observe_core_drops(uint64_t total) {
        if (total != counters.core_rejected_full) { counters.core_rejected_full = total; loss(); }
    }
    void touch_overflow() { ++counters.touch_report_overflows; loss(); }
    void suspend(bool value) {
        if (counters.suspended == value) return;
        counters.suspended = value;
        if (value) {
            const auto discarded = counters.pending + counters.status_pending;
            counters.discarded_shutdown += discarded;
            if (discarded) loss();
            clear_pending();
        }
    }
    // Alternate edge/status work when both are pending; preserve FIFO order
    // among edge records, round-robin status slots to avoid starvation.
    bool pop(UIEvent &out, int64_t now_us, bool allow_overflow = true) {
        if (!has_work()) return false;
        if (allow_overflow && counters.reconciliation_pending) {
            counters.reconciliation_pending = false;
            out = {event::Overflow{}, now_us};
        } else if (counters.status_pending && (prefer_status || !counters.pending)) {
            for (size_t n = 0; n < statuses.size(); ++n) {
                const auto index = (next_status + n) % statuses.size();
                const auto mask = uint16_t(1U << index);
                if (!(status_mask & mask)) continue;
                out = statuses[index];
                status_mask &= ~mask;
                --counters.status_pending;
                next_status = (index + 1) % statuses.size();
                break;
            }
            prefer_status = false;
        } else if (counters.pending) {
            out = fifo[head];
            head = (head + 1) % fifo.size();
            --counters.pending;
            prefer_status = true;
        } else return false;
        return true;
    }
    void delivered() { ++counters.delivered; }
    void discard_for_shutdown() { ++counters.discarded_shutdown; loss(); }
};
}
