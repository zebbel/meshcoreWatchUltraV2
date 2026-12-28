#pragma once

#include "Events.h" // Existing system value payloads; do not duplicate them.
#include "Display.h"
#include <stddef.h>
#include <stdint.h>
#include <variant>
#include <type_traits>

namespace watch_ui {
    namespace event {
        // Hints only; use the corresponding cached component getters for data.
        struct BatteryStatusChanged {};
        struct MotionOrientationChanged { uint32_t revision; };
        struct MotionStationary { uint32_t sequence; };
        struct MotionSignificant { uint32_t sequence; };
        struct ShutdownConfirmation { uint32_t sequence; };
        struct PowerStatusChanged { uint32_t revision; };
        struct UsbStorageStatusChanged { uint32_t revision; };
        struct DisplayTransition { display::Status status; };
        struct DisplayStatusChanged { uint32_t revision; };
        enum class SwipeDirection : uint8_t { Left, Right, Up, Down };
        struct TouchCancelled { uint16_t x, y; };
        struct Tap { uint16_t x, y; };
        struct DoubleTap { uint16_t x, y; };
        struct LongPress { uint16_t x, y; };
        struct Swipe { uint16_t start_x, start_y, x, y; SwipeDirection direction; };
        struct Overflow {}; // Reconcile snapshots and inspect events::get_stats().
    }

    using EventPayload = std::variant<
        ::events::ButtonPressed, ::events::ButtonReleased,
        ::events::TouchPressed, ::events::TouchMoved, ::events::TouchReleased,
        ::events::WristTilt, ::events::ChargerConnected, ::events::ChargerDisconnected,
        ::events::PowerKeyShortPressed, ::events::MessageReceived, ::events::MessageInboxChanged,
        ::events::GpsFixAcquired, ::events::GpsFixLost, ::events::SystemReady, ::events::MeshCoreReady,
        ::events::MeshCoreStateChanged, ::events::MeshCoreDataChanged, ::events::MeshCoreCommandCompleted,
        ::events::GpsStatusChanged, ::events::ButtonLongPressed, ::events::MotionStatusChanged,
        ::events::BluetoothLinkChanged,
        event::BatteryStatusChanged, event::MotionOrientationChanged, event::MotionStationary,
        event::MotionSignificant, event::ShutdownConfirmation, event::PowerStatusChanged,
        event::DisplayTransition, event::DisplayStatusChanged, event::Overflow,
        ::events::ButtonShortPressed, event::TouchCancelled, event::Tap, event::DoubleTap,
        event::LongPress, event::Swipe, event::UsbStorageStatusChanged>;

    template<class T> constexpr uint8_t event_index() {
        return static_cast<uint8_t>(EventPayload{T{}}.index());
    }
    enum class EventType : uint8_t {
        ButtonPressed = event_index<::events::ButtonPressed>(),
        ButtonReleased = event_index<::events::ButtonReleased>(),
        TouchPressed = event_index<::events::TouchPressed>(),
        TouchMoved = event_index<::events::TouchMoved>(),
        TouchReleased = event_index<::events::TouchReleased>(),
        WristTilt = event_index<::events::WristTilt>(),
        ChargerConnected = event_index<::events::ChargerConnected>(),
        ChargerDisconnected = event_index<::events::ChargerDisconnected>(),
        PowerKeyShortPressed = event_index<::events::PowerKeyShortPressed>(),
        MessageReceived = event_index<::events::MessageReceived>(),
        MessageInboxChanged = event_index<::events::MessageInboxChanged>(),
        GpsFixAcquired = event_index<::events::GpsFixAcquired>(),
        GpsFixLost = event_index<::events::GpsFixLost>(),
        SystemReady = event_index<::events::SystemReady>(),
        MeshCoreReady = event_index<::events::MeshCoreReady>(),
        MeshCoreStateChanged = event_index<::events::MeshCoreStateChanged>(),
        MeshCoreDataChanged = event_index<::events::MeshCoreDataChanged>(),
        MeshCoreCommandCompleted = event_index<::events::MeshCoreCommandCompleted>(),
        GpsStatusChanged = event_index<::events::GpsStatusChanged>(),
        ButtonLongPressed = event_index<::events::ButtonLongPressed>(),
        MotionStatusChanged = event_index<::events::MotionStatusChanged>(),
        BluetoothLinkChanged = event_index<::events::BluetoothLinkChanged>(),
        BatteryStatusChanged = event_index<event::BatteryStatusChanged>(),
        MotionOrientationChanged = event_index<event::MotionOrientationChanged>(),
        MotionStationary = event_index<event::MotionStationary>(),
        MotionSignificant = event_index<event::MotionSignificant>(),
        ShutdownConfirmation = event_index<event::ShutdownConfirmation>(),
        PowerStatusChanged = event_index<event::PowerStatusChanged>(),
        DisplayTransition = event_index<event::DisplayTransition>(),
        DisplayStatusChanged = event_index<event::DisplayStatusChanged>(),
        Overflow = event_index<event::Overflow>(),
        ButtonShortPressed = event_index<::events::ButtonShortPressed>(),
        TouchCancelled = event_index<event::TouchCancelled>(),
        Tap = event_index<event::Tap>(),
        DoubleTap = event_index<event::DoubleTap>(),
        LongPress = event_index<event::LongPress>(),
        Swipe = event_index<event::Swipe>(),
        UsbStorageStatusChanged = event_index<event::UsbStorageStatusChanged>(),
        Count = std::variant_size_v<EventPayload>
    };
    struct UIEvent {
        EventPayload payload{};
        // Monotonic host observation/bridge receipt time; for raw touch the
        // driver report timestamp, for a due gesture the dispatch time. Not a physical edge timestamp.
        int64_t received_at_us = 0;
        EventType type() const { return static_cast<EventType>(payload.index()); }
        template<class T> const T *get_if() const { return std::get_if<T>(&payload); }
    };
    static_assert(std::is_trivially_copyable_v<UIEvent> &&
                  std::is_nothrow_copy_assignable_v<UIEvent> && sizeof(UIEvent) <= 32,
                  "Review the approved event RAM budget before increasing record size");
    static_assert(static_cast<unsigned>(EventType::Count) <= 64);

    namespace events {
        constexpr size_t queue_capacity = 64;
        constexpr size_t dispatch_budget = 16;
        constexpr size_t status_capacity = 10;
        struct Stats {
            uint64_t accepted = 0, delivered = 0, coalesced = 0;
            uint64_t dropped_full = 0, discarded_unsubscribed = 0, discarded_shutdown = 0;
            uint64_t input_records = 0, input_callbacks = 0, discarded_disabled = 0;
        uint64_t core_rejected_full = 0, touch_report_overflows = 0;
            size_t pending = 0, status_pending = 0, high_watermark = 0;
            bool reconciliation_pending = false, suspended = false, core_observer_installed = false;
        };
        // Global application subscriptions, owner task only (not ISR-safe).
        // Initially empty. Idempotent; no automatic replay of old events.
        // Unsubscribe discards pending global delivery of that type; screen delivery
        // is independently subscribed. Internal pointer,
        // policy reconciliation and shutdown processing are independent.
        esp_err_t subscribe(EventType type);
        esp_err_t unsubscribe(EventType type);
        // Task-safe read queries, including before UI startup; not ISR-safe.
        bool is_subscribed(EventType type);
        Stats get_stats();
    }
}
