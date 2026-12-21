#include "ScreenManager.h"
#include "TimerManager.h"
#include "EventBridge.h"
#include "watch_ui.h"
#include "PowerService.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "ui.h"
#include <array>
#include <cstring>

// Only ui.c is compiled with the symbol rename. Other EEZ translation units
// and application code keep the normal C gateway symbol.
extern "C" void watch_ui_generated_loadScreen(enum ScreensEnum);
namespace watch_ui {
namespace {
using navigation::ScreenId;
constexpr auto count = static_cast<size_t>(_SCREEN_ID_LAST - _SCREEN_ID_FIRST + 1);
static_assert(_SCREEN_ID_FIRST == 1 && count > 0);
static_assert(sizeof(objects) >= count * sizeof(lv_obj_t *));
struct Slot {
    lv_obj_t *object = nullptr;
    Screen *screen = nullptr;
    timer_detail::Owner timer{nullptr, nullptr, true};
    uint64_t subscriptions = 0;
};
std::array<Slot, count> slots{};
ScreenId selected_id = navigation::none, pending = navigation::none;
ScreenId previous_id = navigation::none;
ScreenId physical_id = navigation::none;
bool registration_open = false, initialized = false, finished = false;
bool display_awake = false, suspended = false, loaded = false, dirty = false;
bool wake_called = false, loaded_signal = false;
int64_t transition_deadline = timer_detail::never;
// Guard only against a stalled generated transition; normal completion is
// driven by LV_EVENT_SCREEN_LOADED, not by an assumed fade duration.
constexpr int64_t transition_limit_us = 2000000;
Slot *find(ScreenId id) {
    return id >= _SCREEN_ID_FIRST && id <= _SCREEN_ID_LAST ? &slots[id - _SCREEN_ID_FIRST] : nullptr;
}
Slot *find(const Screen &screen) {
    for (auto &s : slots) if (s.screen == &screen) return &s;
    return nullptr;
}
Slot *current() { return find(selected_id); }
bool allowed() { return is_owner_task() && initialized; }
bool screen_visible() { return finished && display_awake && !suspended && loaded && !dirty && current(); }
uint64_t bit(EventType type) {
    return static_cast<unsigned>(type) < static_cast<unsigned>(EventType::Count) ?
        uint64_t{1} << static_cast<unsigned>(type) : 0;
}
void sync_context(bool new_recipient = false) {
    auto *s = screen_visible() ? current() : nullptr;
    timer_manager::set_context(display_awake, suspended, s && s->screen ? &s->timer : nullptr);
    event_bridge::set_screen_subscriptions(s && s->screen ? s->subscriptions : 0, new_recipient);
}
void loaded_cb(lv_event_t *e) {
    auto *physical = find(physical_id);
    if (physical && lv_event_get_target(e) == physical->object)
        loaded_signal = true;
}
void begin_load() {
    if (!dirty || !loaded || !current()) return;
    if (physical_id == selected_id) { dirty = false; return; }
    physical_id = selected_id;
    loaded = loaded_signal = false;
    dirty = false;
    transition_deadline = esp_timer_get_time() + transition_limit_us;
    watch_ui_generated_loadScreen(static_cast<ScreensEnum>(physical_id));
}
}
namespace screen_manager {
esp_err_t init() {
    if (!is_owner_task() || initialized) return ESP_ERR_INVALID_STATE;
    // Match the exact current export contract: screen pointers occupy the
    // first contiguous fields of objects (ui.c indexes the same table).
    for (size_t i = 0; i < slots.size(); ++i) {
        std::memcpy(&slots[i].object, reinterpret_cast<const unsigned char *>(&objects) + i * sizeof(lv_obj_t *), sizeof(lv_obj_t *));
        if (!slots[i].object) return ESP_ERR_INVALID_STATE;
        for (size_t j = 0; j < i; ++j) if (slots[j].object == slots[i].object) return ESP_ERR_INVALID_STATE;
    }
    // ui_init() has already called the original generated loader. Discover
    // its actual target rather than hardcoding Main (LVGL 9.5 public getter).
    const auto *loading = lv_display_get_screen_loading(nullptr);
    const auto *initial = loading ? loading : lv_screen_active();
    for (size_t i = 0; i < slots.size(); ++i)
        if (slots[i].object == initial) selected_id = physical_id = static_cast<ScreenId>(i + _SCREEN_ID_FIRST);
    if (!current()) return ESP_ERR_INVALID_STATE;
    for (auto &s : slots) lv_obj_add_event_cb(s.object, loaded_cb, LV_EVENT_SCREEN_LOADED, nullptr);
    loaded = loading == nullptr && lv_screen_active() == current()->object;
    initialized = registration_open = true;
    return ESP_OK;
}
void finish_registration() {
    registration_open = false;
    for (auto &s : slots) if (s.screen) s.screen->init();
    finished = true;
    if (current() && current()->screen) current()->screen->on_enter();
}
bool apply_selection(bool rendering) {
    if (!finished || pending == navigation::none || suspended) return false;
    const auto id = pending;
    pending = navigation::none;
    if (id == selected_id) return false;
    // Commit logical selection now, but serialize generated fades. An older
    // in-flight fade can finish while routing stays disabled.
    dirty = true;
    sync_context(true);
    if (current() && current()->screen) current()->screen->on_exit();
    previous_id = selected_id;
    selected_id = id;
    dirty = physical_id != selected_id;
    if (current()->screen) current()->screen->on_enter();
    if (rendering) begin_load();
    sync_context(true);
    return true;
}
void prepare_wake() {
    if (!finished) return;
    if (current()->screen) current()->screen->on_wake();
    wake_called = true;
    if (dirty && loaded) begin_load();
    else if (!loaded) transition_deadline = esp_timer_get_time() + transition_limit_us;
}
void before_sleep() {
    display_awake = false;
    sync_context(true);
    transition_deadline = timer_detail::never;
    if (wake_called && current() && current()->screen) current()->screen->on_sleep();
    wake_called = false;
}
void set_context(bool awake, bool held) {
    const bool was_visible = screen_visible();
    display_awake = awake;
    suspended = held;
    if (held) pending = navigation::none;
    sync_context(was_visible != screen_visible());
}
esp_err_t reconcile(bool &became_ready) {
    became_ready = false;
    if (!initialized) return ESP_OK;
    if (loaded_signal) {
        loaded_signal = false;
        if (lv_screen_active() == find(physical_id)->object) {
            loaded = true;
            transition_deadline = timer_detail::never;
            if (dirty) begin_load();
            if (loaded && !dirty) {
                became_ready = true;
                sync_context(true);
            }
        }
    }
    const auto *loading = lv_display_get_screen_loading(nullptr);
    if ((loaded && (loading || lv_screen_active() != find(physical_id)->object)) ||
        (!loaded && loading && loading != find(physical_id)->object)) return ESP_ERR_INVALID_STATE;
    if (!loaded && transition_deadline != timer_detail::never && esp_timer_get_time() >= transition_deadline)
        return ESP_ERR_TIMEOUT;
    return ESP_OK;
}
void fault() {
    pending = navigation::none;
    wake_called = false;
    transition_deadline = timer_detail::never;
    display_awake = false;
    sync_context(true);
}
bool ready() { return initialized && loaded && !dirty; }
bool has_pending() { return pending != navigation::none; }
int64_t deadline() { return transition_deadline; }
const timer_detail::Owner *timer_owner(const Screen &screen) {
    if (!allowed()) return nullptr;
    const auto *s = find(screen);
    return s ? &s->timer : nullptr;
}
esp_err_t set_subscription(const Screen &screen, EventType type, bool enabled) {
    if (!allowed()) return ESP_ERR_INVALID_STATE;
    auto *s = find(screen);
    if (!s) return ESP_ERR_INVALID_STATE;
    const auto mask = bit(type);
    if (!mask) return ESP_ERR_INVALID_ARG;
    if (enabled) s->subscriptions |= mask;
    else s->subscriptions &= ~mask;
    sync_context();
    return ESP_OK;
}
bool subscribed(const Screen &screen, EventType type) {
    if (!allowed()) return false;
    const auto *s = find(screen);
    return s && (s->subscriptions & bit(type));
}
bool will_change_selection() { return pending!=navigation::none && pending!=selected_id; }
void dispatch_activity(const input::Activity &activity) {
    if (!allowed() || !finished || suspended || will_change_selection() ||
        services::power_service::get_status().ui_suspend_requested ||
        display::get_status().state == display::State::fault) return;
    if (auto *s = current(); s && s->screen) s->screen->on_activity(activity);
}
bool dispatch(const UIEvent &item, bool *consumed) {
    if (!screen_visible() || (pending != navigation::none && pending != selected_id)) return false;
    auto *s = current();
    if (!s->screen || !(s->subscriptions & bit(item.type()))) return false;
    const bool result = s->screen->on_event(item);
    if (consumed) *consumed = result;
    return true;
}
}
namespace navigation {
esp_err_t register_screen(ScreenId id, lv_obj_t *object, Screen &screen) {
    if (!allowed() || !registration_open) return ESP_ERR_INVALID_STATE;
    auto *s = find(id);
    if (!s || !object || s->object != object) return ESP_ERR_INVALID_ARG;
    if (s->screen || find(screen)) return ESP_ERR_INVALID_STATE;
    s->screen = &screen;
    s->timer = {[](void *ctx, TimerId timer_id) { static_cast<Screen *>(ctx)->on_timer(timer_id); }, &screen, true};
    return ESP_OK;
}
esp_err_t show(ScreenId id) {
    if (!allowed() || suspended || services::power_service::get_status().ui_suspend_requested || display::get_status().state == display::State::fault) return ESP_ERR_INVALID_STATE;
    if (!find(id)) return ESP_ERR_INVALID_ARG;
    pending = id;
    return ESP_OK;
}
esp_err_t back() {
    if (!allowed() || !screen_visible() || pending != none ||
        services::power_service::get_status().ui_suspend_requested)
        return ESP_ERR_INVALID_STATE;
    const auto status = display::get_status();
    if (status.state != display::State::awake || !status.requested_awake || status.shutdown_held)
        return ESP_ERR_INVALID_STATE;
    auto *s = current();
    return s->screen ? s->screen->on_back() : ESP_ERR_NOT_SUPPORTED;
}
ScreenId selected() { return allowed() ? selected_id : none; }
ScreenId previous() { return allowed() ? previous_id : none; }
ScreenId requested() { return allowed() ? (pending != none ? pending : selected_id) : none; }
ScreenId visible() { return allowed() && screen_visible() ? selected_id : none; }
bool is_transitioning() { return allowed() && !screen_manager::ready(); }
}
esp_err_t Screen::subscribe(EventType t) { return screen_manager::set_subscription(*this, t, true); }
esp_err_t Screen::unsubscribe(EventType t) { return screen_manager::set_subscription(*this, t, false); }
bool Screen::is_subscribed(EventType t) const { return screen_manager::subscribed(*this, t); }
}
extern "C" void loadScreen(enum ScreensEnum id) {
    const auto err = watch_ui::navigation::show(id);
    if (err != ESP_OK) ESP_LOGW("WatchUI", "EEZ navigation rejected: %s", esp_err_to_name(err));
}
