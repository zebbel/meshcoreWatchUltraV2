#include "EventBridge.h"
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
bool dispatch() {
    bool delivered = false;
    // The owner handles suspension before reaching this function. Recheck
    // the current PowerService request between callbacks; no cross-task wait.
    bool overflow_delivered = false;
    for (size_t n = 0; n < events::dispatch_budget; ++n) {
        if (services::power_service::get_status().ui_suspend_requested) return delivered;
        const int64_t now = esp_timer_get_time();
        UIEvent item{};
        portENTER_CRITICAL(&lock);
        const bool got = queue.pop(item, now, !overflow_delivered);
        portEXIT_CRITICAL(&lock);
        if (!got) return delivered;
        if (services::power_service::get_status().ui_suspend_requested) {
            portENTER_CRITICAL(&lock);
            queue.discard_for_shutdown();
            portEXIT_CRITICAL(&lock);
            return delivered;
        }
        if (item.type() == EventType::Overflow) overflow_delivered = true;
        const bool consumed = application::on_event(item);
        delivered = true;
        // Screen registration/propagation arrives in 8.4. No LVGL input
        // cancellation based on this return value until the 8.5 arbitration.
        (void)consumed;
        portENTER_CRITICAL(&lock);
        queue.delivered();
        portEXIT_CRITICAL(&lock);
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
