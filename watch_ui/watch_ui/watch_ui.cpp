#include "watch_ui.h"
#include "Application.h"
#include "EventBridge.h"
#include "TimerManager.h"
#include "ScreenManager.h"
#include "LvglPort.h"
#include "CO5300.h"
#include "CST9217.h"
#include "Buttons.h"
#include "AXP2101.h"
#include "BHI260AP.h"
#include "Startup.h"
#include "PowerService.h"
#include "ui.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <algorithm>
#include <atomic>
#include <limits>

#if !LV_FONT_MONTSERRAT_20 || !LV_FONT_MONTSERRAT_28 || !LV_FONT_MONTSERRAT_30
#error "Enable Montserrat 20, 28 and 30 in sdkconfig; see docs/WatchUI.md."
#endif

namespace watch_ui {
namespace {
namespace panel = hardware::co5300;
namespace touch = hardware::cst9217;
namespace motion = hardware::bhi260ap;
namespace power = services::power_service;
constexpr char tag[] = "WatchUI";
constexpr uint32_t stack_bytes = 16384;
constexpr UBaseType_t priority = 4;
constexpr int64_t pointer_interval = 33000;
constexpr int64_t never = std::numeric_limits<int64_t>::max();
constexpr unsigned touch_capacity = 16;

// Main is the only producer; WatchUI the only consumer. No allocation, I/O,
// LVGL calls or notifications under this short internal-memory critical section.
struct Inputs {
    touch::Status finger{};
    uint32_t boot = 0, power = 0, wrist = 0;
    bool vbus_valid = false, vbus = false;
    services::power_service::Status shutdown{};
};
struct Batch {
    Inputs latest{};
    touch::Status reports[touch_capacity]{};
    unsigned count = 0;
    bool overflow = false;
};
portMUX_TYPE bridge_lock = portMUX_INITIALIZER_UNLOCKED;
Batch pending{};
Inputs previous{}; // Main only
bool have_previous = false;
std::atomic<TaskHandle_t> owner{nullptr};

Inputs read_inputs(hardware::axp2101::BatteryState &battery, motion::Status &motion_status) {
    Inputs in;
    in.finger = touch::get_status();
    const auto keys = hardware::buttons::get_status();
    in.boot = keys.boot.press_sequence;
    in.power = keys.power.short_sequence;
    motion_status = motion::get_status();
    in.wrist = motion_status.wrist_sequence;
    battery = hardware::axp2101::get_battery_state();
    in.vbus_valid = battery.valid;
    in.vbus = battery.charger_connected;
    in.shutdown = power::get_status();
    return in;
}
bool finger_changed(const touch::Status &a, const touch::Status &b) {
    return a.state != b.state || a.mode != b.mode || a.pressed != b.pressed ||
           a.press_sequence != b.press_sequence || a.x != b.x || a.y != b.y;
}
Batch take_batch() {
    portENTER_CRITICAL(&bridge_lock);
    Batch b = pending;
    pending.count = 0;
    pending.overflow = false;
    portEXIT_CRITICAL(&bridge_lock);
    return b;
}
int64_t now() { return esp_timer_get_time(); }
TickType_t ticks_until(int64_t deadline) {
    if (deadline == never) return portMAX_DELAY;
    const int64_t delta = deadline - now();
    if (delta <= 0) return 1; // Fairness at zero LVGL deadline.
    constexpr uint64_t rate = configTICK_RATE_HZ;
    const uint64_t us = static_cast<uint64_t>(delta);
    const uint64_t ticks = (us / 1000000) * rate +
        ((us % 1000000) * rate + 999999) / 1000000;
    return static_cast<TickType_t>(std::min<uint64_t>(ticks, static_cast<uint64_t>(portMAX_DELAY) - 1));
}

// All mutable controller state below belongs exclusively to WatchUI.
// Only the published display value is read from other tasks.
portMUX_TYPE display_lock = portMUX_INITIALIZER_UNLOCKED;
display::Status display_status{}, published_display{};
bool application_initialized = false;
bool display_pending = false, brightness_pending = false;
// Mode selection is a mechanism; the application supplies the off-screen mode.
bool touch_wake_enabled = false, touch_policy_pending = true;
lv_indev_t *pointer = nullptr;
bool pointer_pressed = false, suppress_touch = true;
lv_point_t position{};
uint32_t pointer_sequence = 0;
bool awake = false, faulted = false;
int64_t next_lvgl = never, next_pointer = never;
bool refresh_pending = false, refreshing = false;
Inputs seen{};
bool shutdown_hold = false, shutdown_was_awake = false, shutdown_was_faulted = false;
uint32_t shutdown_transaction = 0, recovery_reported = 0;

void publish_display() {
    ++display_status.revision;
    portENTER_CRITICAL(&display_lock);
    published_display = display_status;
    portEXIT_CRITICAL(&display_lock);
    // Calls before owner creation have no subscribers. A status hint is
    // replaceable; applied state transitions are separate ordered events.
    event_bridge::post(event::DisplayStatusChanged{display_status.revision});
}
void set_display_state(display::State state) {
    if (display_status.state == state) return;
    display_status.state = state;
    screen_manager::set_context(state == display::State::awake, shutdown_hold);
    publish_display();
    event_bridge::post(event::DisplayTransition{display_status});
    // This temporary hook runs only on the owner, outside all locks. Any
    // display requests from callbacks are deferred until a safe boundary.
    if (application_initialized) {
        const auto snapshot = display_status;
        application::display_changed(snapshot);
    }
}
void set_requested_awake(bool value) {
    if (display_status.requested_awake == value) return;
    display_status.requested_awake = value;
    publish_display();
}
touch::Mode offscreen_touch_mode() {
    return touch_wake_enabled ? touch::Mode::wake_only : touch::Mode::sleeping;
}
bool commands_allowed() {
    return is_owner_task() && display_status.state != display::State::uninitialized &&
           !faulted && !shutdown_hold && !power::get_status().ui_suspend_requested;
}

void read_pointer(lv_indev_t *, lv_indev_data_t *data) {
    data->point = position;
    data->state = pointer_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->continue_reading = false;
}
void reset_pointer() {
    pointer_pressed = false;
    next_pointer = never;
    suppress_touch = true;
    if (pointer) lv_indev_reset(pointer, nullptr); // cancel, not a synthetic click
}
bool process_touch(const touch::Status &s) {
    if (s.state != touch::State::ready || s.mode != touch::Mode::active) {
        reset_pointer();
        return false;
    }
    if (suppress_touch) {
        if (!s.pressed) suppress_touch = false;
        return false;
    }
    if (s.pressed && (s.x >= panel::width || s.y >= panel::height)) {
        reset_pointer();
        return false;
    }
    if (pointer_pressed && s.pressed && s.press_sequence != pointer_sequence) {
        // A primary-contact replacement may coalesce between Main passes.
        // Cancel the prior gesture rather than generate a false release/click.
        reset_pointer();
        return false;
    }
    const bool changed = pointer_pressed != s.pressed || (s.pressed &&
        (position.x != s.x || position.y != s.y));
    if (!changed) return false;
    position.x = s.x; position.y = s.y;
    pointer_pressed = s.pressed;
    pointer_sequence = s.press_sequence;
    lv_indev_read(pointer);
    next_pointer = pointer_pressed ? now() + pointer_interval : never;
    return true;
}
void fail(esp_err_t err) {
    if (!faulted) ESP_LOGE(tag, "UI unavailable: %s; continuing headless", esp_err_to_name(err));
    if (!faulted) display_status.last_error = err;
    faulted = true;
    awake = false;
    display_pending = brightness_pending = touch_policy_pending = false;
    reset_pointer();
    if (pointer) lv_indev_enable(pointer, false);
    lvgl_port::suspend();
    const auto sleep_err = panel::sleep();
    if (sleep_err != ESP_OK) ESP_LOGW(tag, "Display cleanup: %s", esp_err_to_name(sleep_err));
    touch::request_mode(offscreen_touch_mode());
    next_lvgl = next_pointer = never;
    screen_manager::fault();
    set_display_state(display::State::fault);
}
void refresh_generated() {
    // This is a work-triggered refresh, not an LVGL timer or periodic tick.
    // Coalesce requests; don't feed requests made by ui_tick back into itself.
    refresh_pending = false;
    refreshing = true;
    ui_tick();
    refreshing = false;
}
void service_lvgl() {
    uint32_t delay = LV_NO_TIMER_READY;
    const auto err = lvgl_port::service(delay);
    if (err != ESP_OK) { fail(err); return; }
    next_lvgl = delay == LV_NO_TIMER_READY ? never : now() + static_cast<int64_t>(delay) * 1000;
    bool completed = false;
    const auto prior_transition_deadline = screen_manager::deadline();
    const auto nav_err = screen_manager::reconcile(completed);
    if (nav_err != ESP_OK) { fail(nav_err); return; }
    if (!screen_manager::ready() && screen_manager::deadline() != prior_transition_deadline) {
        // Reconcile may have started a serialized fade after lv_timer_handler
        // returned. Its old delay does not describe the newly created work.
        next_lvgl = now();
        refresh_pending = true;
    }
    if (completed) {
        refresh_pending = true;
        if (display_status.state == display::State::awake) {
            reset_pointer();
            lv_indev_enable(pointer, true);
            const auto finger = touch::get_status();
            suppress_touch = finger.state != touch::State::ready || finger.mode != touch::Mode::active || finger.pressed;
        }
    }
}
void sleep_display() {
    screen_manager::before_sleep();
    set_display_state(display::State::sleeping_pending);
    reset_pointer();
    lv_indev_enable(pointer, false);
    lvgl_port::suspend();
    const auto err = panel::sleep();
    awake = false;
    next_lvgl = next_pointer = never;
    touch::request_mode(offscreen_touch_mode());
    touch_policy_pending = false;
    if (err != ESP_OK) { fail(err); return; }
    set_display_state(display::State::sleeping);
    ESP_LOGI(tag, "Display sleeping");
}
void wake_display() {
    if (faulted || awake) return;
    set_display_state(display::State::waking);
    reset_pointer();
    lv_indev_enable(pointer, false);
    auto err = panel::wake();
    if (err == ESP_OK) err = lvgl_port::resume();
    if (err != ESP_OK) { fail(err); return; }
    // Finish the selected generated transition while blank; completion is
    // observed from LVGL, not guessed from a fixed animation delay.
    screen_manager::prepare_wake();
    awake = true;
    refresh_generated();
    while (!screen_manager::ready()) {
        if (power::get_status().ui_suspend_requested) { sleep_display(); return; }
        service_lvgl();
        if (faulted) return;
        if (screen_manager::ready()) break;
        vTaskDelay(ticks_until(std::min(screen_manager::deadline(), next_lvgl)));
    }
    refresh_generated();
    if (power::get_status().ui_suspend_requested) { sleep_display(); return; }
    err = lvgl_port::refresh_full();
    if (err == ESP_OK && power::get_status().ui_suspend_requested) { sleep_display(); return; }
    if (err == ESP_OK) err = panel::show();
    if (err != ESP_OK) { fail(err); return; }
    touch::request_mode(touch::Mode::active);
    lv_indev_enable(pointer, true);
    // A held wake contact cannot reach LVGL until an active-mode release.
    // Reconcile the current sample even if the mode request is idempotent.
    const auto finger = touch::get_status();
    suppress_touch = finger.state != touch::State::ready ||
                     finger.mode != touch::Mode::active || finger.pressed;
    const auto shown_at = now();
    next_lvgl = shown_at;
    set_display_state(display::State::awake);
    ESP_LOGI(tag, "Display awake");
}
void apply_requests() {
    // Never re-enter a panel transition from an LVGL/application callback.
    // A Main-side shutdown can be newer than the bridge snapshot.
    if (!display_pending && !brightness_pending && !touch_policy_pending && !screen_manager::has_pending()) return;
    if (faulted || shutdown_hold || power::get_status().ui_suspend_requested) return;
    if (screen_manager::apply_selection(awake)) {
        refresh_pending = true;
        if (awake) {
            next_lvgl = now(); // a load queued after the last handler needs service
            reset_pointer();
            const bool ready = screen_manager::ready();
            lv_indev_enable(pointer, ready);
            if (ready) {
                const auto finger = touch::get_status();
                suppress_touch = finger.state != touch::State::ready || finger.mode != touch::Mode::active || finger.pressed;
            }
        }
    }
    if (brightness_pending) {
        brightness_pending = false;
        const auto value = display_status.requested_brightness_percent;
        const auto err = panel::set_brightness(value);
        if (err != ESP_OK) { fail(err); return; }
        if (display_status.applied_brightness_percent != value) {
            display_status.applied_brightness_percent = value;
            publish_display();
        }
    }
    if (power::get_status().ui_suspend_requested) return;
    if (display_pending) {
        display_pending = false; // callbacks may submit the next target
        if (display_status.requested_awake && !awake) wake_display();
        else if (!display_status.requested_awake && awake) sleep_display();
    }
    if (!faulted && touch_policy_pending) {
        touch_policy_pending = false;
        if (!awake) touch::request_mode(offscreen_touch_mode());
    }
}
void suspend_for_shutdown(uint32_t transaction) {
    shutdown_hold = true;
    screen_manager::set_context(false, true);
    screen_manager::before_sleep();
    shutdown_transaction = transaction;
    shutdown_was_awake = awake;
    shutdown_was_faulted = faulted;
    // Cancel ordinary pending power requests; the recovery target is the
    // prior applied state, not an unexecuted application command.
    display_pending = false;
    display_status.requested_awake = false;
    display_status.shutdown_held = true;
    publish_display();
    if (!faulted && awake) set_display_state(display::State::sleeping_pending);
    reset_pointer();
    if (pointer) lv_indev_enable(pointer, false);
    lvgl_port::suspend();
    const auto err = panel::get_status().state == panel::State::sleeping ? ESP_OK : panel::sleep();
    awake = false;
    next_lvgl = next_pointer = never;
    const auto touch_err = touch::request_mode(touch::Mode::sleeping);
    if (err != ESP_OK) {
        if (!faulted) display_status.last_error = err;
        faulted = true;
        set_display_state(display::State::fault);
    } else if (!faulted) set_display_state(display::State::sleeping);
    power::report_ui(transaction, true, err != ESP_OK ? err : touch_err);
}
void resume_after_shutdown() {
    shutdown_hold = false;
    screen_manager::set_context(false, false);
    display_status.shutdown_held = false;
    display_status.requested_awake = shutdown_was_awake && !faulted;
    publish_display();
    // System recovery restores prior applied state. Whether external power
    // should wake an otherwise sleeping display is the application's policy.
    if (display_status.requested_awake) wake_display();
    else touch::request_mode(offscreen_touch_mode());
    const auto err = faulted && !shutdown_was_faulted ? ESP_FAIL : ESP_OK;
    power::report_ui(shutdown_transaction, false, err);
    recovery_reported = shutdown_transaction;
}
void task(void *) {
    startup::wait();
    auto b = take_batch();
    seen = b.latest;
    const auto err = lvgl_port::init();
    if (err != ESP_OK) { fail(err); }
    else {
        pointer = lv_indev_create();
        if (!pointer) fail(ESP_ERR_NO_MEM);
        else {
            lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
            lv_indev_set_display(pointer, lvgl_port::get_display());
            lv_indev_set_read_cb(pointer, read_pointer);
            lv_indev_set_mode(pointer, LV_INDEV_MODE_EVENT);
            lv_indev_enable(pointer, false);
            ui_init();
            const auto initial = panel::get_status();
            display_status.requested_brightness_percent = initial.brightness_percent;
            display_status.applied_brightness_percent = initial.brightness_percent;
            if (initial.state != panel::State::sleeping) {
                fail(initial.last_error != ESP_OK ? initial.last_error : ESP_ERR_INVALID_STATE);
            } else {
                set_display_state(display::State::sleeping);
                timer_manager::init();
                const auto nav_err = screen_manager::init();
                if (nav_err != ESP_OK) fail(nav_err);
                else {
                    application_initialized = true;
                    application::init(); // startup visibility is an application decision
                    screen_manager::finish_registration();
                    // Seed the last-valid normal charger indication before the first
                    // frame, just as the old owner retained its initial sample.
                    application::PolicyInput initial_input{};
                    initial_input.charger_valid = seen.vbus_valid;
                    initial_input.charger_connected = seen.vbus;
                    application::update_policy(initial_input);
                    apply_requests();
                }
            }
        }
    }
    for (;;) {
        b = take_batch();
        const bool key = b.latest.boot != seen.boot || b.latest.power != seen.power ||
            b.latest.shutdown.confirmation_sequence != seen.shutdown.confirmation_sequence;
        const bool wrist = b.latest.wrist != seen.wrist;
        const bool touch_press = b.latest.finger.press_sequence != seen.finger.press_sequence;
        const bool input_changed = key || wrist || touch_press ||
            finger_changed(b.latest.finger, seen.finger) || b.count || b.overflow ||
            b.latest.vbus_valid != seen.vbus_valid || b.latest.vbus != seen.vbus ||
            b.latest.shutdown.revision != seen.shutdown.revision;
        seen = b.latest;
        if (seen.shutdown.ui_suspend_requested) {
            event_bridge::suspend(true);
            if (!shutdown_hold || shutdown_transaction != seen.shutdown.transaction)
                suspend_for_shutdown(seen.shutdown.transaction);
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        if (shutdown_hold) {
            event_bridge::suspend(false);
            resume_after_shutdown();
        }
        if (seen.shutdown.phase == power::Phase::recovering && recovery_reported != seen.shutdown.transaction) {
            recovery_reported = seen.shutdown.transaction;
            power::report_ui(recovery_reported, false, ESP_OK);
        }
        // Optional event callbacks run even with a sleeping display. The
        // mandatory input/safety bridge remains independent of subscriptions.
        if (application_initialized && event_bridge::dispatch()) refresh_pending = true;
        if (power::get_status().ui_suspend_requested) {
            // Main may not have forwarded the new suspension snapshot yet.
            // Yield instead of continuing application work or starving Main.
            ulTaskNotifyTake(pdTRUE, 1);
            continue;
        }
        if (faulted) {
            // A previously initialized application may still use Always timers
            // and subscribed events headless. No display/LVGL work on fault.
            if (application_initialized) timer_manager::dispatch();
            auto deadline = timer_manager::next_deadline();
            if (event_bridge::has_work()) deadline = std::min(deadline, now());
            ulTaskNotifyTake(pdTRUE, ticks_until(deadline));
            continue;
        }
        // Bridge only supplies observed changes; it makes no wake/sleep or
        // inactivity decision. Preserve the pre-existing pointer reconciliation.
        bool touch_activity = false;
        if (awake && screen_manager::ready()) {
            if (b.overflow) reset_pointer();
            else for (unsigned i = 0; i < b.count; ++i)
                touch_activity = process_touch(b.reports[i]) || touch_activity;
            touch_activity = process_touch(b.latest.finger) || touch_activity;
        }
        application::PolicyInput input{};
        input.key = key;
        input.wrist = wrist;
        input.touch_press = touch_press;
        input.charger_valid = b.latest.vbus_valid;
        input.charger_connected = b.latest.vbus;
        input.touch_activity = touch_activity;
        input.pointer_held = pointer_pressed;
        application::update_policy(input);
        if (input_changed || touch_activity) refresh_pending = true;
        apply_requests();
        if (faulted) continue;
        // Process current input first so a timer cannot sleep the display on
        // an already-observed activity/charger change. Recheck shutdown at
        // timer dispatch and apply deferred commands after callbacks return.
        if (timer_manager::dispatch()) refresh_pending = true;
        apply_requests();
        if (faulted) continue;
        if (power::get_status().ui_suspend_requested) {
            ulTaskNotifyTake(pdTRUE, 1);
            continue;
        }
        if (awake) {
            const auto t = now();
            if (pointer_pressed && t >= next_pointer) {
                lv_indev_read(pointer);
                next_pointer = now() + pointer_interval;
                refresh_pending = true;
            }
            if (refresh_pending) refresh_generated();
            // Deferred commands from generated refresh or LVGL actions are
            // applied only outside their callbacks, not recursively.
            if (!faulted) service_lvgl();
            apply_requests();
        }
        if (faulted) continue;
        int64_t deadline = timer_manager::next_deadline();
        if (awake) deadline = std::min({deadline, next_lvgl, next_pointer, screen_manager::deadline()});
        if (display_pending || brightness_pending || touch_policy_pending || event_bridge::has_work() ||
            screen_manager::has_pending() || (awake && refresh_pending))
            deadline = std::min(deadline, now());
        ulTaskNotifyTake(pdTRUE, ticks_until(deadline));
    }
}
}

void init() {
    if (owner.load(std::memory_order_acquire)) return;
    // No owner exists here. If task creation previously failed, a retry of
    // this Main-only init may reset that pre-owner failure, as before.
    if (display_status.state == display::State::fault) {
        const auto revision = display_status.revision;
        display_status = {};
        display_status.revision = revision;
        publish_display();
    }
    // Default xTaskCreate uses an internal-capable stack (not PSRAM-specific
    // APIs). The task waits for Startup so Main can publish the handle first.
    TaskHandle_t handle = nullptr;
    if (xTaskCreate(task, "WatchUI", stack_bytes, nullptr, priority, &handle) != pdPASS) {
        display_status.state = display::State::fault;
        display_status.last_error = ESP_ERR_NO_MEM;
        publish_display();
        ESP_LOGE(tag, "Task allocation failed; continuing headless");
        return;
    }
    owner.store(handle, std::memory_order_release);
    event_bridge::init();
    loop();
    ESP_LOGI(tag, "Task created (unpinned, stack=%u bytes, priority=%u)",
             unsigned(stack_bytes), unsigned(priority));
}
void notify_owner() {
    const auto handle = owner.load(std::memory_order_acquire);
    if (handle) xTaskNotifyGive(handle);
}
void loop() {
    const auto handle = owner.load(std::memory_order_acquire);
    if (!handle) return;
    hardware::axp2101::BatteryState battery{};
    motion::Status motion_status{};
    const auto in = read_inputs(battery, motion_status);
    const bool finger = !have_previous || finger_changed(in.finger, previous.finger);
    const bool changed = finger || in.boot != previous.boot || in.power != previous.power ||
        in.wrist != previous.wrist || in.vbus_valid != previous.vbus_valid || in.vbus != previous.vbus ||
        in.shutdown.revision != previous.shutdown.revision;
    if (changed) {
        previous = in;
        have_previous = true;
        bool overflow_started = false;
        portENTER_CRITICAL(&bridge_lock);
        pending.latest = in;
        if (finger) {
            if (pending.count < touch_capacity && !pending.overflow) pending.reports[pending.count++] = in.finger;
            else {
                overflow_started = !pending.overflow;
                pending.count = 0;
                pending.overflow = true;
            }
        }
        portEXIT_CRITICAL(&bridge_lock);
        if (overflow_started) event_bridge::touch_overflow();
        xTaskNotifyGive(handle);
    }
    // Reuse the values already read by the mandatory bridge. Optional status
    // notifications are filtered even when no legacy wake-related value changed.
    event_bridge::sample(battery, motion_status, in.shutdown);
}
bool is_owner_task() {
    const auto handle = owner.load(std::memory_order_acquire);
    return handle && xTaskGetCurrentTaskHandle() == handle;
}

namespace display {
    esp_err_t wake() {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        set_requested_awake(true);
        display_pending = true;
        return ESP_OK;
    }
    esp_err_t sleep() {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        set_requested_awake(false);
        display_pending = true;
        return ESP_OK;
    }
    esp_err_t set_brightness(uint8_t percent) {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        if (percent > 100) return ESP_ERR_INVALID_ARG;
        if (display_status.requested_brightness_percent != percent) {
            display_status.requested_brightness_percent = percent;
            publish_display();
        }
        brightness_pending = true;
        return ESP_OK;
    }
    Status get_status() {
        portENTER_CRITICAL(&display_lock);
        const auto result = published_display;
        portEXIT_CRITICAL(&display_lock);
        return result;
    }
    bool is_awake() { return get_status().state == State::awake; }
}
namespace eez {
    esp_err_t request_refresh() {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        if (!refreshing) refresh_pending = true;
        return ESP_OK;
    }
}
namespace input {
    esp_err_t set_touch_wake_enabled(bool enabled) {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        touch_wake_enabled = enabled;
        touch_policy_pending = true;
        return ESP_OK;
    }
}
}
