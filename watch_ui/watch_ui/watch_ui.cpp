#include "watch_ui.h"
#include "WatchApplication.h"
#include "EventBridge.h"
#include "GestureRecognizer.h"
#include "TouchTracker.h"
#include "BootClassifier.h"
#include "EventBus.h"
#include "Scheduler.h"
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
#error "Enable Montserrat 20, 28 and 30 in sdkconfig; see docs/watch_ui/WatchUI.md."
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
// At most two observed reports per owner pass, each up to three notifications
// (two subscribers each). Reserve four callbacks for the due gestures.
constexpr unsigned touch_budget = 2;
std::atomic<uint32_t> source_mask{15};
std::atomic<uint32_t> boot_threshold{600};
std::atomic<bool> wrist_diagnostics{false};
input_detail::BootClassifier boot_classifier; // Main only
bool source_on(input::Source source) {
    return (source_mask.load(std::memory_order_acquire) & (1U << static_cast<unsigned>(source))) != 0;
}
void log_motion(const motion::Status &m) {
    ESP_LOGI("Wrist", "state=%u requested=0x%x active=0x%x supported=0x%x generation=%lu wrist=%lu at_us=%lld fifo_overflows=%lu malformed=%lu drops=%lu error=%s",
             unsigned(m.state), unsigned(m.requested), unsigned(m.active), unsigned(m.supported),
             static_cast<unsigned long>(m.generation), static_cast<unsigned long>(m.wrist_sequence),
             static_cast<long long>(m.wrist_at_us), static_cast<unsigned long>(m.fifo_overflows),
             static_cast<unsigned long>(m.malformed_reports), static_cast<unsigned long>(m.dropped_events), esp_err_to_name(m.last_error));
}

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
    bool overflow = false, more = false;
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
    const auto classification = boot_classifier.sample(keys.boot,
        source_on(input::Source::Boot) ? boot_threshold.load(std::memory_order_acquire) : 0,
        in.shutdown.ui_suspend_requested, esp_timer_get_time());
    if (classification == input_detail::BootClassifier::Result::Short)
        ::events::publish(::events::ButtonShortPressed{::events::ButtonId::boot});
    if (classification == input_detail::BootClassifier::Result::Long)
        ::events::publish(::events::BootLongPressed{});
    if (boot_classifier.deadline() != never) scheduler::request_deadline(boot_classifier.deadline());
    // Diagnostic logging only for real changes, or the first pass after enable.
    static bool logged=false;
    static motion::Status last{};
    if (wrist_diagnostics.load(std::memory_order_acquire)) {
        if (!logged || motion_status.wrist_sequence != last.wrist_sequence || motion_status.state != last.state ||
            motion_status.requested != last.requested || motion_status.active != last.active ||
            motion_status.supported != last.supported || motion_status.generation != last.generation ||
            motion_status.dropped_events != last.dropped_events || motion_status.last_error != last.last_error ||
            motion_status.fifo_overflows != last.fifo_overflows || motion_status.malformed_reports != last.malformed_reports) log_motion(motion_status);
        last=motion_status; logged=true;
    } else logged=false;
    return in;
}
bool finger_changed(const touch::Status &a, const touch::Status &b) {
    return a.state != b.state || a.mode != b.mode || a.pressed != b.pressed ||
           a.press_sequence != b.press_sequence || a.x != b.x || a.y != b.y ||
           a.dropped_events != b.dropped_events || a.last_error != b.last_error;
}
Batch take_batch(bool drain_all=false) {
    portENTER_CRITICAL(&bridge_lock);
    Batch b = pending;
    b.count = drain_all ? pending.count : std::min(pending.count, touch_budget);
    for (unsigned i=b.count; i<pending.count; ++i) pending.reports[i-b.count] = pending.reports[i];
    pending.count -= b.count;
    b.more = pending.count != 0;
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
input::ActivityHandler activity_handler = nullptr;
display::TransitionHandler transition_handler = nullptr;
bool display_pending = false, brightness_pending = false;
// Mode selection is a mechanism; the application supplies the off-screen mode.
bool touch_wake_enabled = false, touch_policy_pending = true;
input::WakeTouchPolicy wake_touch_policy = input::WakeTouchPolicy::Consume;
input::GestureSettings gesture_settings{};
bool gesture_config_pending = false;
input_detail::Recognizer recognizer;
input_detail::TouchTracker tracker;
bool captured=false, began_asleep=false, forward_wake=false;
navigation::ScreenId contact_screen=navigation::none;
int64_t visible_since=0;
size_t input_callbacks=0; // reset once per owner pass
uint32_t activity_touch_seq=0;
uint32_t last_touch_drops=0;
int64_t last_touch_at=0;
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
    // Optional observer, outside locks. Commands remain deferred/interlocked.
    if (transition_handler) {
        const auto snapshot = display_status;
        transition_handler(snapshot);
    }
}
void set_requested_awake(bool value) {
    if (display_status.requested_awake == value) return;
    display_status.requested_awake = value;
    publish_display();
}
touch::Mode offscreen_touch_mode() {
    return source_on(input::Source::Touch) && touch_wake_enabled ? touch::Mode::wake_only : touch::Mode::sleeping;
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
bool input_event(EventPayload payload, int64_t at) {
    if (!application_initialized || shutdown_hold || power::get_status().ui_suspend_requested) return false;
    const auto before=input_callbacks;
    const bool consumed=event_bridge::dispatch_input(UIEvent{payload,at},input_callbacks,
        contact_screen!=navigation::none && contact_screen==navigation::visible());
    if (before!=input_callbacks) refresh_pending=true;
    return consumed;
}
void cancel_contact(bool notify = true) {
    if (tracker.cancel() && notify && application_initialized && !shutdown_hold)
        input_event(event::TouchCancelled{tracker.last_x(),tracker.last_y()},now());
    recognizer.cancel();
    captured=forward_wake=false; contact_screen=navigation::none;
    reset_pointer();
}
void capture_contact() {
    captured=true;
    forward_wake=false;
    reset_pointer();
}
bool process_touch(const touch::Status &s) {
    const bool valid=source_on(input::Source::Touch) && s.state==touch::State::ready && s.last_error==ESP_OK &&
        (s.mode==touch::Mode::active || s.mode==touch::Mode::wake_only) &&
        (!s.pressed || (s.x<panel::width && s.y<panel::height));
    // A core EventBus rejection is not necessarily a missing hardware sample,
    // but we cannot prove continuity from it. Fail closed for gesture/widget input.
    if (s.dropped_events!=last_touch_drops) {
        last_touch_drops=s.dropped_events;
        cancel_contact();
        tracker.seed(s.pressed,s.press_sequence);
        return false;
    }
    const auto change=tracker.sample(valid,s.pressed,s.press_sequence,s.x,s.y);
    using Change=input_detail::TouchTracker::Change;
    const auto at=std::max(last_touch_at,std::min(s.sampled_at_us,now()));
    last_touch_at=at;
    const auto sink=[&](EventPayload payload){return input_event(payload,at);};
    if (change==Change::Cancel || change==Change::Discontinuity || !valid) {
        if (change==Change::Cancel) input_event(event::TouchCancelled{tracker.last_x(),tracker.last_y()},at);
        recognizer.cancel(); captured=forward_wake=false; contact_screen=navigation::none; reset_pointer();
        return false;
    }
    if (change==Change::Press) {
        captured=false; began_asleep=!awake || at<visible_since; forward_wake=false;
        contact_screen=(!began_asleep && screen_manager::ready()) ? navigation::visible() : navigation::none;
        recognizer.press(s.x,s.y,at,sink);
        if (input_event(::events::TouchPressed{s.x,s.y},at)) capture_contact();
        // Do not forward contacts that began without a visible screen.
        if (began_asleep || contact_screen==navigation::none) suppress_touch=true;
        else if (!captured) suppress_touch=false;
    } else if (change==Change::Move) {
        recognizer.move(s.x,s.y);
        if (input_event(::events::TouchMoved{s.x,s.y},at)) capture_contact();
    } else if (change==Change::Release) {
        const auto x=tracker.last_x(), y=tracker.last_y();
        if (input_event(::events::TouchReleased{x,y},at)) capture_contact();
        if (recognizer.release(x,y,at,sink)) capture_contact();
    }
    if (power::get_status().ui_suspend_requested || screen_manager::will_change_selection() ||
        (display_pending && !display_status.requested_awake) || !source_on(input::Source::Touch)) {
        if (tracker.active()) capture_contact();
        reset_pointer();
        return false;
    }
    if (!awake || !screen_manager::ready() || s.mode!=touch::Mode::active) return false;
    // Explicit wake forwarding can admit only the original still-held contact.
    if (forward_wake && tracker.active() && s.pressed && tracker.sequence()==s.press_sequence && !captured)
        suppress_touch=false;
    if (captured || suppress_touch || (s.pressed && !tracker.active())) {
        const bool activity=!began_asleep && captured && change!=Change::None;
        if (!s.pressed) { suppress_touch=false; captured=forward_wake=false; }
        return activity;
    }
    if (pointer_pressed && s.pressed && s.press_sequence!=pointer_sequence) {
        cancel_contact(); return false;
    }
    const bool changed=pointer_pressed!=s.pressed || (s.pressed && (position.x!=s.x || position.y!=s.y));
    if (changed) {
        position.x=s.x; position.y=s.y; pointer_pressed=s.pressed; pointer_sequence=s.press_sequence;
        lv_indev_read(pointer);
        next_pointer=pointer_pressed?now()+pointer_interval:never;
    }
    if (!s.pressed) captured=forward_wake=false;
    return changed;
}
void fail(esp_err_t err) {
    if (!faulted) ESP_LOGE(tag, "UI unavailable: %s; continuing headless", esp_err_to_name(err));
    if (!faulted) display_status.last_error = err;
    faulted = true;
    awake = false;
    display_pending = brightness_pending = touch_policy_pending = false;
    cancel_contact(false);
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
            visible_since=now();
            cancel_contact();
            lv_indev_enable(pointer, source_on(input::Source::Touch));
            const auto finger = touch::get_status();
            suppress_touch = finger.state != touch::State::ready || finger.mode != touch::Mode::active || finger.pressed;
        }
    }
}
void sleep_display() {
    cancel_contact();
    screen_manager::before_sleep();
    set_display_state(display::State::sleeping_pending);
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
    // Context changes invalidate delayed tap/long recognition; retain raw contact
    // identity only for the explicitly selected held-wake behavior.
    recognizer.cancel();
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
    touch::request_mode(source_on(input::Source::Touch) ? touch::Mode::active : touch::Mode::sleeping);
    lv_indev_enable(pointer, source_on(input::Source::Touch));
    // A held wake contact cannot reach LVGL until an active-mode release.
    // Reconcile the current sample even if the mode request is idempotent.
    const auto finger = touch::get_status();
    forward_wake = wake_touch_policy==input::WakeTouchPolicy::ForwardIfHeld && began_asleep &&
        tracker.active() && !captured && finger.state==touch::State::ready && finger.last_error==ESP_OK && finger.pressed &&
        finger.press_sequence==tracker.sequence() && finger.dropped_events==last_touch_drops &&
        finger.x<panel::width && finger.y<panel::height;
    suppress_touch = !forward_wake && (finger.state != touch::State::ready ||
                     finger.mode != touch::Mode::active || finger.pressed);
    const auto shown_at = now();
    visible_since=shown_at;
    next_lvgl = shown_at;
    set_display_state(display::State::awake);
    ESP_LOGI(tag, "Display awake");
}
void apply_requests() {
    // Never re-enter a panel transition from an LVGL/application callback.
    // A Main-side shutdown can be newer than the bridge snapshot.
    if (!display_pending && !brightness_pending && !touch_policy_pending && !screen_manager::has_pending()) return;
    if (faulted || shutdown_hold || power::get_status().ui_suspend_requested) return;
    if (screen_manager::will_change_selection()) {
        // Cancel before changing the recipient; no stale screen delivery.
        if (awake) cancel_contact();
        else recognizer.cancel();
    }
    if (screen_manager::apply_selection(awake)) {
        refresh_pending = true;
        if (awake) {
            next_lvgl = now(); // a load queued after the last handler needs service
            reset_pointer();
            const bool ready = screen_manager::ready();
            lv_indev_enable(pointer, ready && source_on(input::Source::Touch));
            if (ready) {
                visible_since=now();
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
        if (!source_on(input::Source::Touch)) { cancel_contact(); if (pointer) lv_indev_enable(pointer,false); }
        else if (awake && screen_manager::ready()) lv_indev_enable(pointer,true);
        touch::request_mode(awake && source_on(input::Source::Touch) ? touch::Mode::active : offscreen_touch_mode());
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
    cancel_contact(false);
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
    auto b = take_batch(true);
    seen = b.latest;
    tracker.seed(seen.finger.pressed,seen.finger.press_sequence);
    activity_touch_seq=seen.finger.press_sequence;
    last_touch_drops=seen.finger.dropped_events;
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
                    if (activity_handler) {
                        input::Activity initial_input{};
                        initial_input.charger_valid = seen.vbus_valid;
                        initial_input.charger_connected = seen.vbus;
                        activity_handler(initial_input);
                    }
                    apply_requests();
                }
            }
        }
    }
    for (;;) {
        b = take_batch();
        input_callbacks=0;
        const bool key = (source_on(input::Source::Boot) && b.latest.boot != seen.boot) ||
            (source_on(input::Source::Power) && b.latest.power != seen.power) ||
            b.latest.shutdown.confirmation_sequence != seen.shutdown.confirmation_sequence;
        const bool wrist = source_on(input::Source::Wrist) && b.latest.wrist != seen.wrist;
        const bool touch_press = source_on(input::Source::Touch) && b.latest.finger.press_sequence != seen.finger.press_sequence;
        const bool input_changed = key || wrist || touch_press ||
            finger_changed(b.latest.finger, seen.finger) || b.count || b.overflow ||
            b.latest.vbus_valid != seen.vbus_valid || b.latest.vbus != seen.vbus ||
            b.latest.shutdown.revision != seen.shutdown.revision;
        seen = b.latest;
        if (seen.shutdown.ui_suspend_requested) {
            (void)take_batch(true); // discard retained input during shutdown
            event_bridge::suspend(true);
            if (!shutdown_hold || shutdown_transaction != seen.shutdown.transaction)
                suspend_for_shutdown(seen.shutdown.transaction);
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        const bool recovering_now=shutdown_hold;
        if (shutdown_hold) {
            b=take_batch(true); b.count=0; b.more=false;
            tracker.seed(b.latest.finger.pressed,b.latest.finger.press_sequence);
            activity_touch_seq=b.latest.finger.press_sequence;
            last_touch_drops=b.latest.finger.dropped_events;
            event_bridge::suspend(false);
            resume_after_shutdown();
        }
        if (seen.shutdown.phase == power::Phase::recovering && recovery_reported != seen.shutdown.transaction) {
            recovery_reported = seen.shutdown.transaction;
            power::report_ui(recovery_reported, false, ESP_OK);
        }
        // Optional event callbacks run even with a sleeping display. The
        // mandatory input/safety bridge remains independent of subscriptions.
        if (faulted && application_initialized && event_bridge::dispatch()) refresh_pending = true;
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
        if (gesture_config_pending) { recognizer.configure(gesture_settings); gesture_config_pending=false; }
        if (b.overflow) { cancel_contact(); tracker.seed(b.latest.finger.pressed,b.latest.finger.press_sequence); }
        else {
            for (unsigned i=0;i<b.count && !power::get_status().ui_suspend_requested;++i)
                touch_activity=process_touch(b.reports[i]) || touch_activity;
            // Do not leap over queued observations or synthesize missing edges.
            if (!b.more && !b.count) touch_activity=process_touch(b.latest.finger) || touch_activity;
        }
        if (!b.more && !power::get_status().ui_suspend_requested && !gesture_config_pending) {
            // The fresh snapshot may be newer than this batch. If so, wait for
            // Main to forward it before a deadline can classify the held contact.
            const auto current=touch::get_status();
            if (!finger_changed(current,b.latest.finger)) {
                const auto at=now();
                if (recognizer.advance(at,[&](EventPayload p){return input_event(p,at);})) capture_contact();
            }
        }
        // Keep two callback slots for a possible context cancellation at the
        // subsequent display/navigation boundary. At most one held contact.
        const size_t reserve=tracker.active()?2:0;
        if (application_initialized && input_callbacks+reserve<events::dispatch_budget &&
            event_bridge::dispatch(events::dispatch_budget-input_callbacks-reserve)) refresh_pending=true;
        if (power::get_status().ui_suspend_requested) {
            ulTaskNotifyTake(pdTRUE,1);
            continue;
        }
        input::Activity activity{};
        activity.key = key && !recovering_now;
        activity.wrist = wrist && !recovering_now;
        const auto processed_seq=b.more && b.count ? b.reports[b.count-1].press_sequence : b.latest.finger.press_sequence;
        activity.touch_press=source_on(input::Source::Touch) && processed_seq!=activity_touch_seq;
        activity_touch_seq=processed_seq;
        activity.charger_valid = b.latest.vbus_valid;
        activity.charger_connected = b.latest.vbus;
        activity.touch_activity = touch_activity;
        activity.pointer_held = awake && (pointer_pressed || (tracker.active() && captured && !began_asleep));
        if (activity_handler) activity_handler(activity);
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
        int64_t deadline = std::min(timer_manager::next_deadline(),recognizer.deadline());
        if (awake) deadline = std::min({deadline, next_lvgl, next_pointer, screen_manager::deadline()});
        if (display_pending || brightness_pending || touch_policy_pending || event_bridge::has_work() ||
            screen_manager::has_pending() || b.more || gesture_config_pending || (awake && refresh_pending))
            deadline = std::min(deadline, now());
        ulTaskNotifyTake(pdTRUE, ticks_until(deadline));
    }
}
}

namespace input_detail {
bool allows_event(const EventPayload &payload) {
    return std::visit([](const auto &p) {
        using T=std::decay_t<decltype(p)>;
        if constexpr (std::is_same_v<T, ::events::ButtonPressed> || std::is_same_v<T, ::events::ButtonReleased> ||
                      std::is_same_v<T, ::events::ButtonLongPressed> || std::is_same_v<T, ::events::ButtonShortPressed>)
            return source_on(p.button==::events::ButtonId::boot ? input::Source::Boot : input::Source::Power);
        else if constexpr (std::is_same_v<T,::events::PowerKeyShortPressed>) return source_on(input::Source::Power);
        else if constexpr (std::is_same_v<T,::events::WristTilt>) return source_on(input::Source::Wrist);
        else if constexpr (std::is_same_v<T,::events::TouchPressed> || std::is_same_v<T,::events::TouchMoved> ||
            std::is_same_v<T,::events::TouchReleased> || std::is_same_v<T,event::Tap> || std::is_same_v<T,event::DoubleTap> ||
            std::is_same_v<T,event::LongPress> || std::is_same_v<T,event::Swipe>) return source_on(input::Source::Touch);
        else return true;
    },payload);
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
    esp_err_t set_transition_handler(TransitionHandler handler) {
        if (!is_owner_task() || !application_initialized) return ESP_ERR_INVALID_STATE;
        transition_handler = handler;
        return ESP_OK;
    }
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
    esp_err_t set_activity_handler(ActivityHandler handler) {
        if (!is_owner_task() || !application_initialized) return ESP_ERR_INVALID_STATE;
        activity_handler = handler;
        return ESP_OK;
    }
    esp_err_t request_activity_update() {
        if (!is_owner_task() || !application_initialized) return ESP_ERR_INVALID_STATE;
        notify_owner();
        return ESP_OK;
    }
    esp_err_t set_source_enabled(Source source, bool enabled) {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        const auto i=static_cast<unsigned>(source);
        if (i>static_cast<unsigned>(Source::Power)) return ESP_ERR_INVALID_ARG;
        if (source==Source::Wrist && !motion::request_enabled(motion::Feature::wrist,enabled)) return ESP_FAIL;
        const uint32_t bit=1U<<i;
        if (enabled) source_mask.fetch_or(bit,std::memory_order_release);
        else { source_mask.fetch_and(~bit,std::memory_order_release); event_bridge::drop_disabled_input(); }
        if (source==Source::Touch) touch_policy_pending=true;
        if (source==Source::Boot) scheduler::wake();
        return ESP_OK;
    }
    esp_err_t set_wake_touch_policy(WakeTouchPolicy value) {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        if (value!=WakeTouchPolicy::Consume && value!=WakeTouchPolicy::ForwardIfHeld) return ESP_ERR_INVALID_ARG;
        wake_touch_policy=value;
        return ESP_OK;
    }
    esp_err_t configure_gestures(const GestureSettings &value) {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        if (!input_detail::Recognizer::valid(value)) return ESP_ERR_INVALID_ARG;
        gesture_settings=value; gesture_config_pending=true;
        return ESP_OK;
    }
    GestureSettings get_gesture_settings() { return is_owner_task()?gesture_settings:GestureSettings{}; }
    esp_err_t set_boot_long_press_ms(uint32_t value) {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        boot_threshold.store(value,std::memory_order_release); scheduler::wake(); return ESP_OK;
    }
    esp_err_t set_wrist_diagnostics(bool value) {
        if (!is_owner_task()) return ESP_ERR_INVALID_STATE;
        wrist_diagnostics.store(value,std::memory_order_release); scheduler::wake(); return ESP_OK;
    }
    esp_err_t log_wrist_status() {
        if (!is_owner_task()) return ESP_ERR_INVALID_STATE;
        log_motion(motion::get_status()); return ESP_OK;
    }
    esp_err_t set_touch_wake_enabled(bool enabled) {
        if (!commands_allowed()) return ESP_ERR_INVALID_STATE;
        touch_wake_enabled = enabled;
        touch_policy_pending = true;
        return ESP_OK;
    }
}
}
