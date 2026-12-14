# Application developer guide (Stage 8)

[WatchUI](WatchUI.md) · [EEZ](EEZ.md) · [MeshCore API](../meshcore/ApplicationAPI.md) · [Services](../services/README.md)

Stage 8.1 separates user-owned code into [`watch_ui/application/`](../../watch_ui/application/). Stage 8.6 completes the initial application migration; 8.7 documents and checks the published framework; Stage 8.8 implements your requested reference application ([flow and code map](ApplicationFlow.md)); see the [living specification](../WATCH_UI_STAGE8.md). Work in `Application.cpp` and `ApplicationController.cpp`, not the removed legacy source, generated screens or low-level owner loops. Stage 8.2 provides [global event subscriptions and on_event](Events.md). Stage 8.3 supplies the [32-slot timer API](Timers.md). Stage 8.4 provides [individual screen classes, lifecycle, screen-owned timers and subscriptions](Screens.md). Stage 8.5 adds [input, configurable gestures and source controls](Input.md). Use C++ bounded callbacks. All examples below are snippets for the existing UI owner, not a new task/entry point. Include the appropriate public header; check component dependencies when adding includes (e.g. direct pairing status from `Bluetooth.h` requires the Bluetooth component dependency if not already available). Avoid holding borrowed LVGL object pointers in other tasks.

## Where execution starts and what to change

The ESP-IDF entry point is `main/main.cpp::app_main()`. Main starts the existing WatchUI task; the owner initializes LVGL and generated EEZ objects, calls `application::init()`, initializes registered screen instances, enters the selected screen and applies deferred requests. Only this owner may use LVGL. During ordinary operation it reconciles input, dispatches subscribed events, calls the optional activity observer, applies navigation/display requests, dispatches eligible timers and services rendering if awake. See [task flow](../TASKS.md).

For Stage 8.8, describe a behavior first (e.g. what the watch should show on wake, during charging, or when a message arrives). Choose global policy vs screen-local logic, subscribe to needed events, use a timer only when necessary, and update the existing EEZ objects from the owner. Do not add a periodic Main/UI tick just to watch a flag.

| Question | Mechanism |
|---|---|
| What happens when the watch starts? | `application::init()` in `Application.cpp` |
| What happens on a global input/message/status event? | `events::subscribe()` + `application::on_event()`; return true only to consume |
| What happens on each screen? | Static `Screen` subclass, `init/on_enter/on_exit/on_wake/on_sleep`, screen event/timer callbacks |
| What happens after a delay? | Global `timer::start()` or screen `start_timer()`; choose eligibility |
| When should the display illuminate? | Explicit `display::wake/sleep`; optional activity/transition observers for reliable wake policy |
| How to select a screen? | `navigation::show()`; separate logical selection from actual visibility |
| How to refresh a generated binding? | Work-triggered refresh, or `eez::request_refresh()`; no fixed application tick |

The examples in the linked pages are instructional only, not compiled alternatives. Existing default behavior stays unchanged in Stage 8.7. See the [regression and cleanup record](Regression.md) for the audited framework and outstanding physical checks.

## Which API to use

| Need | Preferred interface | Avoid |
| --- | --- | --- |
| Clock | `services::time_service::read_utc` | Direct RTC register writes |
| Battery | `hardware::axp2101::get_battery_state` | Repeated PMU I2C queries |
| Steps | `hardware::bhi260ap::get_status`, explicit refresh | Assuming count persists across reset |
| Position | `services::gps_service::get_status`, `request_position`, temporary override | Starting competing UART owner |
| Pairing screen | `hardware::bluetooth::get_status().active_pairing_pin` when a current passkey exists | Logging the passkey or treating an old PIN as current |
| Display power / brightness | `watch_ui::display::wake/sleep/set_brightness/get_status` | Direct CO5300 power/gate |
| Normal timeout and wake policy | `application/ApplicationController.cpp`; application-owned `WatchSettings.h` and `watch_ui::get_settings/set_settings` compatibility API | Hardcoded framework policy |
| Touch | [Input.h](../../watch_ui/watch_ui/include/Input.h), raw/gesture subscriptions, native LVGL events | Competing CST9217 mode control |
| Contacts, node state | `meshcore::get_application_status`, revision getters | Reading internal runtime pointers |
| Messaging | `send_private_message` / `send_channel_message` + result ledger | Direct radio or BLE packet send |
| Shutdown | `power_service::get_status/request_shutdown` | PMU direct power_off |

## Where to write your code now

| File | Ownership and purpose |
|---|---|
| `application/Application.cpp` | Owns all five static screen instances, registers them, and forwards framework callbacks to the display policy. |
| `application/ApplicationController.cpp` | Your ordinary wake, sleep, timeout, brightness and source policy. Initial behavior migrated from Stage 7. |
| `application/Application.h` | Private policy declarations; required framework hooks are in `WatchApplication.h`. |
| `application/include/WatchSettings.h` | Public settings API; defaults and validation ranges come from `WatchSettingsFields.inc`. |
| `application/WatchSettings.cpp` | Settings RAM owner, INI codec, explicit SD save/load and recovery. |
| `application/StatusOverlay.cpp` / `StatusOverlay.h` | Passive EEZ overlay objects on the LVGL top layer; centralized event/wake refresh. |
| `application/sources.cmake` | Explicit user application source list, included by existing WatchUI component. |
| `application/screens/` | Info, Main, Charging, Pairing, Shutdown and future screen classes; instances live in Application.cpp. |
| `watch_ui/watch_ui/include/Screen.h`, `Navigation.h` | Static registration, lifecycle, selection, screen timer/subscription interfaces. |
| `watch_ui/watch_ui/include/Display.h` | Framework display commands and cached status; no normal display policy. |

The old `WatchApplication.cpp` is an uncompiled, comment-only migration notice and is removed by Stage 8.7 local cleanup. `WatchApplication.h` declares the three required framework hooks. The application is still part of the existing WatchUI component; do not create a second UI task or independent ESP-IDF component with circular dependencies.

Example `Application.cpp` hook (adapt the existing functions, do not add duplicate definitions):

```cpp
#include "Application.h"
#include "Display.h"
#include "Timer.h"
#include "AXP2101.h"
#include "TimeService.h"
#include "MeshCoreApp.h"

namespace watch_ui::application {
    void init() {
        // Retain the five navigation::register_screen calls from the delivered init.
        policy::init();           // register observers and apply user-owned defaults
        timer::start(1, 1000, true, TimerMode::DisplayAwake); // example: handle result
        display::wake();         // explicitly choose startup visibility
    }
    void on_timer(TimerId id) {
        if (policy::on_timer(id)) return; // preserve default inactivity timer
        if (id != 1) return;
        const auto battery = hardware::axp2101::get_battery_state();
        uint32_t utc = 0;
        const auto time_error = services::time_service::read_utc(utc);
        meshcore::ApplicationStatus node{};
        meshcore::get_application_status(node);
        // Update existing LVGL objects only from this owner task.
        // Respect battery.valid/percentage_valid and time_error.
        // node.mesh.runtime_ready is not proof of radio/BLE readiness.
    }
}
```

`display::wake()` and `sleep()` are deferred, owner-only commands. For example, an EEZ action can request sleep by calling `watch_ui::display::sleep()`; the controller safely suspends rendering after the callback returns. `get_status()` distinguishes requested target from actual applied state. The supplied `ApplicationController.cpp` keeps the display awake during actual charging or pairing, not merely while USB is connected. Adjust ordinary application policy there if you want different behavior. The controller does not override your normal policy. `input::set_touch_wake_enabled()` changes off-screen scan mode only, not the decision to illuminate the display. Use `input::set_source_enabled` for independent touch/wrist/ordinary button gates; wrist leaves steps unchanged. Return true from a raw press handler to capture the contact before widgets. See [Input](Input.md).

The supplied application already boots dark unless actual charging or pairing requires wake. The example above intentionally requests a wake. Select a different existing EEZ screen using `navigation::show(id)` or native EEZ `loadScreen()` on the owner. Both use the same deferred lifecycle gateway. Select while asleep without waking, or explicitly call `display::wake()` as policy. Retain the five static registrations when editing the delivered `application::init()`; see [Screens](Screens.md) for a screen class example. The supplied policy registers optional `input::set_activity_handler` and `display::set_transition_handler` observers in `policy::init()`. These are public mechanisms, not mandatory policy hooks. To replace the default behavior, remove the policy init/timer calls and register your own observers if needed. The input observer provides loss-resistant snapshot activity before timers independently of optional events; typed events remain the preferred interface for individual notifications. See [WatchUI](WatchUI.md). Cache previous values, update widgets only on meaningful changes, and keep memory bounded. There is no compulsory application tick. Explicit timers control recurring work; eligible Always timers can run asleep. Refresh from current snapshots on wake. No standalone background animation/task. Subscribed events can execute while asleep; do not assume event receipt wakes the display. See [Events](Events.md) for examples and all available event types.

## Persistent application settings

The supplied app uses `watch_ui::Settings`, declared in `application/include/WatchSettings.h`. The defaults and file keys are defined once in `application/include/WatchSettingsFields.inc`. At startup, the WatchUI owner reads `/sdcard/application/settings.ini` before the ordinary page selection and applies the loaded preferences. Missing settings take their defaults. Missing SD/file or invalid configuration does not prevent normal watch startup and does not cause a file write.

Use the owner-only API to change settings in RAM, then explicitly save:

```cpp
#include "WatchSettings.h"

// Run on the WatchUI owner, outside drawing and time-critical callbacks.
auto settings = watch_ui::get_settings();
settings.brightness_percent = 60;
const auto applied = watch_ui::set_settings(settings);
if (applied == ESP_OK && watch_ui::settings_dirty()) {
    const auto saved = watch_ui::save_settings();
    // Report saved/error in the future settings screen.
}
```

`set_settings()` and `reset_settings()` never access the SD card. `load_settings()` explicitly reloads from disk and `save_settings()` explicitly writes the current accepted RAM preferences. Inspect the error result of each action. The existing SD request/session/release interface is used; there is no new task, periodic settings write or NVS schema. An exceptional cleanup retry uses application-global timer ID 1 only while SD ownership is retained (ID 0 remains the inactivity timer). See [ApplicationSettings](ApplicationSettings.md) for the complete format, extension procedure, recovery behavior and native acceptance checklist.

## Send a message

```cpp
#include "MeshCoreApp.h"

// Full 32-byte public key selected from a current contact snapshot.
meshcore::CommandId pending_send = 0;
esp_err_t submit_private(const uint8_t key[32]) {
    constexpr char text[] = "Hello";
    return meshcore::send_private_message(key, text, sizeof(text)-1, pending_send);
}
void observe_send() {
    if (!pending_send) return;
    meshcore::CommandResult result{};
    if (!meshcore::get_command_result(pending_send, result)) {
        // Unknown/expired result: don't blindly retry.
        return;
    }
    if (result.state == meshcore::CommandState::succeeded) {
        meshcore::MessageInfo message{};
        if (meshcore::get_message(result.message_id, message)) {
            // Inspect message.delivery for RF progress, not command result.
        }
        // Keep message ID for later updates; command is terminal.
    } else if (result.state == meshcore::CommandState::failed) {
        // Present result.result; no automatic retry.
    }
}
```

Use full keys, not shortened display prefix. For channel selection use opaque channel recipient ID at current revision. Do not create a fake receive message. Inbox is volatile and current IDs expire across reboot. More examples and all operations in [Application API](../meshcore/ApplicationAPI.md).

## Confirmation screen

```cpp
// In the existing activity handler (registered at application init):
void check_shutdown_prompt(const watch_ui::input::Activity &in) {
    if (in.shutdown_confirmation_requested) {
        // Check fresh PowerService status and apply normal navigation priorities.
        // Show user-owned confirmation screen; never request power-off here.
    }
}
void confirmed_shutdown() {
    auto error = services::power_service::request_shutdown();
    // Show immediate refusal if error != ESP_OK.
    // Cancellation does not call request_shutdown().
}
```

Use the explicit `input::Activity` flag for loss-resistant confirmation-page selection. WatchUI owns sequence tracking; do not independently open the same page in the optional `EventType::ShutdownConfirmation` handler. `boot_button_pressed` and `power_button_pressed` (short POWER only) likewise require no application-side counter tracking. Power-off request refuses VBUS/unknown power and is asynchronous. Do not wait synchronously for shutdown inside an LVGL callback.

## General rules

The user application owns screen/display policy, formatting, predefined messages, confirmation and recipient choice. MeshCore owns RF, storage and companion behavior. Service and hardware getters expose current validity, not synthetic values. Avoid long synchronous work, calls to lower-level owner-only APIs, core EventBus registry changes from UI (use WatchUI subscriptions instead), or new polling tasks. Protect user-generated export and persisted identity/data. Extended physical testing was deferred; investigate observed problems during normal use.

## Stage 8.8 reference application

The active policy is `ApplicationController.cpp`, with five registered screen classes and shared widget helpers in `UiHelpers.h`. All screen instances have static lifetime in `Application.cpp`; screen class implementation files contain behavior, not separate controller instances. No screen instance is exposed to policy. `ShutdownScreen` handles its buttons and uses normal `navigation::previous()` / `show()` for Cancel. For loss-resistant selected-screen reconciliation, override `Screen::on_activity()` (see [Screens](Screens.md)); no additional task or periodic tick is needed. See [ApplicationFlow](ApplicationFlow.md) for actual behavior. All application preferences can be changed through the compatibility setter and explicitly saved with the persistent settings API. Bluetooth and SD dependencies are declared explicitly and generated C discovery remains automatic.
