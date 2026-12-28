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
        case EventType::UsbStorageStatusChanged: return 9;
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
    uint64_t subscriptions = 0, screen_subscriptions = 0;
    // Recipient bits captured at bridge enqueue; purge only the departing
    // recipient, preserving any other delivery of the same record.
    std::array<uint8_t, events::queue_capacity> fifo_routes{};
    std::array<uint8_t, events::status_capacity> status_routes{};
    uint8_t overflow_routes = 0;
    static constexpr uint8_t global_route = 1, screen_route = 2;
    uint8_t routes(EventType type) const {
        return ((subscriptions & bit(type)) ? global_route : 0) |
               ((screen_subscriptions & bit(type)) ? screen_route : 0);
    }
    void remove_routes(uint64_t mask, uint8_t recipient) {
        size_t kept = 0;
        for (size_t i = 0; i < counters.pending; ++i) {
            const size_t from = (head + i) % fifo.size();
            auto r = fifo_routes[from];
            if (mask & bit(fifo[from].type())) r &= ~recipient;
            if (!r) { ++counters.discarded_unsubscribed; continue; }
            const size_t to = (head + kept++) % fifo.size();
            fifo[to] = fifo[from]; fifo_routes[to] = r;
        }
        counters.pending = kept;
        for (size_t i = 0; i < statuses.size(); ++i) {
            const auto m = uint16_t(1U << i);
            if (!(status_mask & m) || !(mask & bit(statuses[i].type()))) continue;
            status_routes[i] &= ~recipient;
            if (!status_routes[i]) { status_mask &= ~m; --counters.status_pending; ++counters.discarded_unsubscribed; }
        }
        if (mask & bit(EventType::Overflow)) overflow_routes &= ~recipient;
        counters.reconciliation_pending = overflow_routes != 0;
    }
    bool prefer_status = false;
    Stats counters{};
    void loss() {
        overflow_routes |= routes(EventType::Overflow);
        counters.reconciliation_pending = overflow_routes != 0;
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
        remove_routes(bit(type), global_route);
    }
    void set_screen_subscriptions(uint64_t mask, bool new_recipient) {
        const auto removed = new_recipient ? screen_subscriptions : screen_subscriptions & ~mask;
        if (removed) remove_routes(removed, screen_route);
        screen_subscriptions = mask;
    }
    bool screen_subscribed(EventType type) const { return (screen_subscriptions & bit(type)) != 0; }
    void push(const UIEvent &item) {
        const auto type = item.type();
        const auto route = routes(type);
        if (!route || type == EventType::Overflow) return;
        if (counters.suspended) { ++counters.discarded_shutdown; loss(); return; }
        const int index = status_index(type);
        if (index >= 0) {
            const auto mask = uint16_t(1U << index);
            if (status_mask & mask) ++counters.coalesced;
            else { status_mask |= mask; ++counters.status_pending; }
            statuses[index] = item;
            status_routes[index] = route;
            ++counters.accepted;
            return;
        }
        if (counters.pending == fifo.size()) { ++counters.dropped_full; loss(); return; }
        fifo_routes[(head + counters.pending) % fifo.size()] = route;
        fifo[(head + counters.pending) % fifo.size()] = item;
        ++counters.accepted;
        ++counters.pending;
        if (counters.pending > counters.high_watermark) counters.high_watermark = counters.pending;
    }
    template<class Predicate> void discard_disabled(Predicate disabled) {
        size_t kept=0;
        for (size_t i=0;i<counters.pending;++i) {
            const size_t from=(head+i)%fifo.size();
            if (disabled(fifo[from].payload)) { ++counters.discarded_disabled; continue; }
            const size_t to=(head+kept++)%fifo.size();
            fifo[to]=fifo[from]; fifo_routes[to]=fifo_routes[from];
        }
        counters.pending=kept;
    }
    void record_input(size_t callbacks) {
        if (callbacks) { ++counters.input_records; counters.input_callbacks+=callbacks; }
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
    bool pop(UIEvent &out, int64_t now_us, bool allow_overflow = true, uint8_t *recipient = nullptr) {
        if (!has_work()) return false;
        uint8_t route = 0;
        if (allow_overflow && counters.reconciliation_pending) {
            counters.reconciliation_pending = false;
            route = overflow_routes; overflow_routes = 0;
            out = {event::Overflow{}, now_us};
        } else if (counters.status_pending && (prefer_status || !counters.pending)) {
            for (size_t n = 0; n < statuses.size(); ++n) {
                const auto index = (next_status + n) % statuses.size();
                const auto mask = uint16_t(1U << index);
                if (!(status_mask & mask)) continue;
                out = statuses[index];
                route = status_routes[index];
                status_mask &= ~mask;
                --counters.status_pending;
                next_status = (index + 1) % statuses.size();
                break;
            }
            prefer_status = false;
        } else if (counters.pending) {
            out = fifo[head];
            route = fifo_routes[head];
            head = (head + 1) % fifo.size();
            --counters.pending;
            prefer_status = true;
        } else return false;
        if (recipient) *recipient = route;
        return true;
    }
    void delivered() { ++counters.delivered; }
    void discard_for_shutdown() { ++counters.discarded_shutdown; loss(); }
};
}
