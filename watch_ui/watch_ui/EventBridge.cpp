#include "EventBridge.h"
#include "ScreenManager.h"
#include "EventQueue.h"
#include "EventBus.h"
#include "Application.h"
#include "watch_ui.h"
#include "freertos/FreeRTOS.h"
#include "esp_timer.h"
#include "esp_log.h"

namespace watch_ui {
// Internal notification helper in the existing owner source, not a new task.
void notify_owner();
namespace {
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
event_bridge::Queue queue{};
// Owner-only in-flight route, protected by the same queue lock. A global
// callback may remove/re-add the current screen subscription before routing.
bool screen_delivery_pending = false;
EventType dispatch_type = EventType::Count;

void observe_core(const ::events::Event &event) {
    std::visit([](const auto &payload) { event_bridge::post(payload); }, event);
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
    const UIEvent item{payload, esp_timer_get_time()};
    portENTER_CRITICAL(&lock);
    const bool had_work = queue.has_work();
    queue.push(item);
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
    static uint32_t stationary = 0, significant = 0, confirmation = 0, power_revision = 0;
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
    seeded = true;
    last_battery = battery;
    orientation_valid = motion.orientation_valid;
    orientation = motion.orientation;
    stationary = motion.stationary_sequence;
    significant = motion.significant_sequence;
    confirmation = power.confirmation_sequence;
    power_revision = power.revision;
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
bool dispatch() {
    bool delivered = false, overflow_delivered = false;
    size_t callbacks = 0;
    // Reserve room for two handlers before popping a record. Bounded even
    // if global and screen both subscribe, or callbacks change subscriptions.
    for (size_t n = 0; n < events::dispatch_budget && callbacks + 2 <= events::dispatch_budget; ++n) {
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
