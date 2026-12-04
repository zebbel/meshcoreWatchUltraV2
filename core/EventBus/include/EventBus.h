#pragma once

#include <stddef.h>
#include <stdint.h>
#include <type_traits>
#include "Events.h"

namespace events {
    constexpr size_t queue_capacity = 64;
    constexpr size_t subscription_capacity = 32;
    constexpr size_t dispatch_budget = 16;

    using Subscription = uint64_t;
    constexpr Subscription invalid_subscription = 0;

    struct Stats {
        uint64_t accepted = 0;
        uint64_t dispatched = 0;
        uint64_t rejected_full = 0;
        size_t pending = 0;
        size_t high_watermark = 0;
    };

    // Called once from Main. Publishing and stats are task-safe, not ISR-safe.
    void init();
    bool publish(const Event &event);
    Stats stats();

    // Only Main may subscribe/unsubscribe/dispatch, outside callbacks.
    // Subscribers are selected at dispatch time, not publication time.
    bool unsubscribe(Subscription subscription);
    size_t loop();

    namespace detail {
        template<class T> using Callback = void (*)(const T &);
        template<class> struct HandlerTypes;
        template<class... T> struct HandlerTypes<std::variant<T...>> {
            using type = std::variant<Callback<T>..., Callback<Event>>;
        };
        using Handler = typename HandlerTypes<Event>::type;
        Subscription subscribe(Handler handler);
    }

    // One slot for a read-only observer of all dispatched events. Same Main-only
    // registration and callback contract as typed subscriptions.
    inline Subscription subscribe_all(void (*callback)(const Event &)){
        if(callback == nullptr) return invalid_subscription;
        return detail::subscribe(detail::Handler{callback});
    }

    template<class T> Subscription subscribe(void (*callback)(const T &)){
        if(callback == nullptr) return invalid_subscription;
        return detail::subscribe(detail::Handler{callback});
    }
}
