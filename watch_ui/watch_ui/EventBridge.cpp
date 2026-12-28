#include "EventBridge.h"
#include "ScreenManager.h"
#include "EventQueue.h"
#include "EventBus.h"
#include "USBStorageService.h"
#include "WatchApplication.h"
#include "watch_ui.h"
#include "freertos/FreeRTOS.h"
#include "esp_timer.h"
#include "esp_log.h"

namespace watch_ui {
// Internal notification helper in the existing owner source, not a new task.
void notify_owner();
namespace input_detail { bool allows_event(const EventPayload &payload); }
namespace {
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
event_bridge::Queue queue{};
// Owner-only in-flight route, protected by the same queue lock. A global
// callback may remove/re-add the current screen subscription before routing.
bool screen_delivery_pending = false;
EventType dispatch_type = EventType::Count;

void observe_core(const ::events::Event &event) {
    std::visit([](const auto &payload) {
        using T = std::decay_t<decltype(payload)>;
        // The mandatory touch bridge is now the sole UI raw/arbitration path.
        // Other core subscribers still receive the original driver events.
        if constexpr (std::is_same_v<T, ::events::BootLongPressed>)
            event_bridge::post(::events::ButtonLongPressed{::events::ButtonId::boot});
        else if constexpr (!std::is_same_v<T, ::events::TouchPressed> &&
                      !std::is_same_v<T, ::events::TouchMoved> &&
                      !std::is_same_v<T, ::events::TouchReleased>)
            event_bridge::post(payload);
    }, event);
}
bool battery_changed(const hardware::axp2101::BatteryState &a,
                     const hardware::axp2101::BatteryState &b) {
    return a.valid != b.valid || a.percentage != b.percentage ||
        a.percentage_valid != b.percentage_valid || a.voltage_mv != b.voltage_mv ||
        a.voltage_valid != b.voltage_valid || a.charging != b.charging ||
        a.charger_connected != b.charger_connected || a.battery_present != b.battery_present ||
        a.external_power_possible != b.external_power_possible;
}
}
namespace event_bridge {
void init() {
    const bool installed = ::events::subscribe_all(observe_core) != ::events::invalid_subscription;
    portENTER_CRITICAL(&lock);
    queue.set_observer_installed(installed);
    portEXIT_CRITICAL(&lock);
    if (!installed) ESP_LOGE("WatchUI", "EventBus observer unavailable; core UI notifications disabled");
}
void post(EventPayload payload) {
    if (!input_detail::allows_event(payload)) return;
    const UIEvent item{payload, esp_timer_get_time()};
    portENTER_CRITICAL(&lock);
    const bool had_work = queue.has_work();
    if (input_detail::allows_event(payload)) queue.push(item);
    const bool wake = !had_work && queue.has_work();
    portEXIT_CRITICAL(&lock);
    if (wake) notify_owner();
}
void sample(const hardware::axp2101::BatteryState &battery,
            const hardware::bhi260ap::Status &motion,
            const services::power_service::Status &power) {
    // Main-only comparisons. Seed on the initial pass rather than inventing edges.
    static bool seeded = false;
    static hardware::axp2101::BatteryState last_battery{};
    static bool orientation_valid = false;
    static hardware::bhi260ap::Orientation orientation{};
    static uint32_t stationary = 0, significant = 0, confirmation = 0, power_revision = 0, usb_revision = 0;
    const auto usb = services::usb_storage_service::get_status();
    if (seeded) {
        if (battery_changed(battery, last_battery)) post(event::BatteryStatusChanged{});
        if (motion.orientation_valid != orientation_valid ||
            (motion.orientation_valid && motion.orientation != orientation))
            post(event::MotionOrientationChanged{motion.revision});
        if (motion.stationary_sequence != stationary) post(event::MotionStationary{motion.stationary_sequence});
        if (motion.significant_sequence != significant) post(event::MotionSignificant{motion.significant_sequence});
        if (power.confirmation_sequence != confirmation) post(event::ShutdownConfirmation{power.confirmation_sequence});
        if (power.revision != power_revision) post(event::PowerStatusChanged{power.revision});
    }
    // An outstanding settings request must also be delivered on the initial sample.
    if (usb.revision != usb_revision && (seeded || usb.settings_request != 0)) post(event::UsbStorageStatusChanged{usb.revision});
    seeded = true;
    last_battery = battery;
    orientation_valid = motion.orientation_valid;
    orientation = motion.orientation;
    stationary = motion.stationary_sequence;
    significant = motion.significant_sequence;
    confirmation = power.confirmation_sequence;
    power_revision = power.revision;
    usb_revision = usb.revision;
    const auto rejected = ::events::stats().rejected_full;
    portENTER_CRITICAL(&lock);
    const bool had_work = queue.has_work();
    queue.observe_core_drops(rejected);
    const bool wake = !had_work && queue.has_work();
    portEXIT_CRITICAL(&lock);
    if (wake) notify_owner();
}
void touch_overflow() {
    portENTER_CRITICAL(&lock);
    const bool had_work = queue.has_work();
    queue.touch_overflow();
    const bool wake = !had_work && queue.has_work();
    portEXIT_CRITICAL(&lock);
    if (wake) notify_owner();
}
void suspend(bool value) {
    portENTER_CRITICAL(&lock);
    queue.suspend(value);
    portEXIT_CRITICAL(&lock);
}
bool has_work() {
    portENTER_CRITICAL(&lock);
    const bool result = queue.has_work();
    portEXIT_CRITICAL(&lock);
    return result;
}
void set_screen_subscriptions(uint64_t mask, bool new_recipient) {
    portENTER_CRITICAL(&lock);
    if (screen_delivery_pending && (new_recipient || !(mask & (uint64_t{1} << static_cast<unsigned>(dispatch_type)))))
        screen_delivery_pending = false;
    queue.set_screen_subscriptions(mask, new_recipient);
    portEXIT_CRITICAL(&lock);
}
void drop_disabled_input() {
    portENTER_CRITICAL(&lock);
    queue.discard_disabled([](const EventPayload &payload){return !input_detail::allows_event(payload);});
    portEXIT_CRITICAL(&lock);
}
bool dispatch_input(const UIEvent &item, size_t &callbacks, bool allow_screen) {
    if (services::power_service::get_status().ui_suspend_requested || !input_detail::allows_event(item.payload)) return false;
    portENTER_CRITICAL(&lock);
    const auto before=callbacks;
    const bool global = queue.subscribed(item.type());
    screen_delivery_pending = allow_screen && queue.screen_subscribed(item.type());
    dispatch_type = item.type();
    portEXIT_CRITICAL(&lock);
    bool consumed = false;
    if (global) { consumed = application::on_event(item); ++callbacks; }
    portENTER_CRITICAL(&lock);
    const bool to_screen = screen_delivery_pending;
    screen_delivery_pending = false;
    portEXIT_CRITICAL(&lock);
    if (!consumed && to_screen && !services::power_service::get_status().ui_suspend_requested && input_detail::allows_event(item.payload)) {
        if (screen_manager::dispatch(item, &consumed)) ++callbacks;
    }
    portENTER_CRITICAL(&lock);
    queue.record_input(callbacks-before);
    portEXIT_CRITICAL(&lock);
    return consumed;
}
bool dispatch(size_t budget) {
    bool delivered = false, overflow_delivered = false;
    size_t callbacks = 0;
    // Reserve room for two handlers before popping a record. Bounded even
    // if global and screen both subscribe, or callbacks change subscriptions.
    for (size_t n = 0; n < events::dispatch_budget && callbacks + 2 <= budget; ++n) {
        if (services::power_service::get_status().ui_suspend_requested) break;
        const int64_t now = esp_timer_get_time();
        UIEvent item{};
        uint8_t recipients = 0;
        portENTER_CRITICAL(&lock);
        const bool got = queue.pop(item, now, !overflow_delivered, &recipients);
        const bool global = got && (recipients & 1) && queue.subscribed(item.type());
        screen_delivery_pending = got && (recipients & 2) && queue.screen_subscribed(item.type());
        dispatch_type = got ? item.type() : EventType::Count;
        portEXIT_CRITICAL(&lock);
        if (!got) break;
        if (services::power_service::get_status().ui_suspend_requested) {
            portENTER_CRITICAL(&lock);
            queue.discard_for_shutdown();
            screen_delivery_pending = false;
            portEXIT_CRITICAL(&lock);
            break;
        }
        if (!input_detail::allows_event(item.payload)) {
            portENTER_CRITICAL(&lock);
            screen_delivery_pending = false;
            portEXIT_CRITICAL(&lock);
            continue;
        }
        if (item.type() == EventType::Overflow) overflow_delivered = true;
        bool consumed = false, ran = false;
        if (global) { consumed = application::on_event(item); ++callbacks; ran = true; }
        portENTER_CRITICAL(&lock);
        const bool to_screen = screen_delivery_pending;
        screen_delivery_pending = false;
        portEXIT_CRITICAL(&lock);
        if (!consumed && to_screen && !services::power_service::get_status().ui_suspend_requested && screen_manager::dispatch(item)) {
            ++callbacks; ran = true;
        }
        if (ran) {
            delivered = true;
            portENTER_CRITICAL(&lock);
            queue.delivered(); // counts delivered records, not individual callbacks
            portEXIT_CRITICAL(&lock);
        }
    }
    return delivered;
}
}
namespace events {
esp_err_t subscribe(EventType type) {
    if (!is_owner_task()) return ESP_ERR_INVALID_STATE;
    if (!event_bridge::Queue::valid(type)) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&lock);
    queue.subscribe(type);
    portEXIT_CRITICAL(&lock);
    return ESP_OK;
}
esp_err_t unsubscribe(EventType type) {
    if (!is_owner_task()) return ESP_ERR_INVALID_STATE;
    if (!event_bridge::Queue::valid(type)) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&lock);
    queue.unsubscribe(type);
    portEXIT_CRITICAL(&lock);
    return ESP_OK;
}
bool is_subscribed(EventType type) {
    portENTER_CRITICAL(&lock);
    const bool result = queue.subscribed(type);
    portEXIT_CRITICAL(&lock);
    return result;
}
Stats get_stats() {
    portENTER_CRITICAL(&lock);
    const auto result = queue.stats();
    portEXIT_CRITICAL(&lock);
    return result;
}
}
}
