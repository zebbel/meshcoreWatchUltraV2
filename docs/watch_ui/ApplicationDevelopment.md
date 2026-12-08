# Application developer guide (Stage 8)

[WatchUI](WatchUI.md) · [EEZ](EEZ.md) · [MeshCore API](../meshcore/ApplicationAPI.md) · [Services](../services/README.md)

Stage 8.1 separates user-owned code into [`watch_ui/application/`](../../watch_ui/application/). Stage 8.6 completes the initial application migration; 8.7 documents and checks the published framework; Stage 8.8 implements your requested reference application ([flow and code map](ApplicationFlow.md)); see the [living specification](../WATCH_UI_STAGE8.md). Work in `Application.cpp` and `DisplayPolicy.cpp`, not the removed legacy source, generated screens or low-level owner loops. Stage 8.2 provides [global event subscriptions and on_event](Events.md). Stage 8.3 supplies the [32-slot timer API](Timers.md). Stage 8.4 provides [individual screen classes, lifecycle, screen-owned timers and subscriptions](Screens.md). Stage 8.5 adds [input, configurable gestures and source controls](Input.md). Use C++ bounded callbacks. All examples below are snippets for the existing UI owner, not a new task/entry point. Include the appropriate public header; check component dependencies when adding includes (e.g. direct pairing status from `Bluetooth.h` requires the Bluetooth component dependency if not already available). Avoid holding borrowed LVGL object pointers in other tasks.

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
| Normal timeout and wake policy | `application/DisplayPolicy.cpp`; application-owned `WatchSettings.h` and `watch_ui::get_settings/set_settings` compatibility API | Hardcoded framework policy |
| Touch | [Input.h](../../watch_ui/watch_ui/include/Input.h), raw/gesture subscriptions, native LVGL events | Competing CST9217 mode control |
| Contacts, node state | `meshcore::get_application_status`, revision getters | Reading internal runtime pointers |
| Messaging | `send_private_message` / `send_channel_message` + result ledger | Direct radio or BLE packet send |
| Shutdown | `power_service::get_status/request_shutdown` | PMU direct power_off |

## Where to write your code now

| File | Ownership and purpose |
|---|---|
| `application/Application.cpp` | Owns all five static screen instances, registers them, and forwards framework callbacks to the display policy. |
| `application/DisplayPolicy.cpp` | Your ordinary wake, sleep, timeout, brightness and source policy. Initial behavior migrated from Stage 7. |
| `application/Application.h` | Private policy declarations and `get_shutdown_screen()` accessor; required framework hooks are in `WatchApplication.h`. |
| `application/include/WatchSettings.h` | Application settings type and compatible volatile get/set API; startup defaults in DisplayPolicy.cpp. |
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

`display::wake()` and `sleep()` are deferred, owner-only commands. For example, an EEZ action can request sleep by calling `watch_ui::display::sleep()`; the controller safely suspends rendering after the callback returns. `get_status()` distinguishes requested target from actual applied state. The supplied `DisplayPolicy.cpp` keeps the display awake during actual charging or pairing, not merely while USB is connected. Adjust ordinary application policy there if you want different behavior. The controller does not override your normal policy. `input::set_touch_wake_enabled()` changes off-screen scan mode only, not the decision to illuminate the display. Use `input::set_source_enabled` for independent touch/wrist/ordinary button gates; wrist leaves steps unchanged. Return true from a raw press handler to capture the contact before widgets. See [Input](Input.md).

The supplied application already boots dark unless actual charging or pairing requires wake. The example above intentionally requests a wake. Select a different existing EEZ screen using `navigation::show(id)` or native EEZ `loadScreen()` on the owner. Both use the same deferred lifecycle gateway. Select while asleep without waking, or explicitly call `display::wake()` as policy. Retain the five static registrations when editing the delivered `application::init()`; see [Screens](Screens.md) for a screen class example. The supplied policy registers optional `input::set_activity_handler` and `display::set_transition_handler` observers in `policy::init()`. These are public mechanisms, not mandatory policy hooks. To replace the default behavior, remove the policy init/timer calls and register your own observers if needed. The input observer provides loss-resistant snapshot activity before timers independently of optional events; typed events remain the preferred interface for individual notifications. See [WatchUI](WatchUI.md). Cache previous values, update widgets only on meaningful changes, and keep memory bounded. There is no compulsory application tick. Explicit timers control recurring work; eligible Always timers can run asleep. Refresh from current snapshots on wake. No standalone background animation/task. Subscribed events can execute while asleep; do not assume event receipt wakes the display. See [Events](Events.md) for examples and all available event types.

## Application settings and optional persistence

The supplied app uses volatile `watch_ui::Settings` declared in `application/include/WatchSettings.h`; the legacy umbrella/API remain source-compatible. Startup uses `Settings{}` with defaults from `WatchSettings.h`: Info timeout 5,000 ms, Main timeout 10,000 ms, brightness 40%, touch wake and wrist wake enabled. Use `get_settings()` to edit current values. Call `set_settings` from the owner after initialization; it validates both timeouts and brightness, applies framework requests in order, and records each accepted setting. No NVS changes and no automatic save. ID 0 is reserved by the default application, not the framework.

The following **documentation-only** example shows a possible versioned NVS layout, not an approved production schema. Choose a separate owned namespace/key (example `watch_app` / `prefs`) after approval. Encode fields explicitly to avoid padding or ABI-dependent blobs. On missing key/namespace choose defaults; on other errors report them and do not overwrite automatically. Unknown versions are rejected for explicit future migration. Perform storage I/O in a suitable bounded task-context workflow, not an ISR, render callback or latency-sensitive owner callback; send loaded settings to WatchUI for `set_settings`. If implementing the example, declare the existing NVS component dependency, no new storage owner required. See [NVS API](../hardware/NVS.md).

```cpp
#include "WatchSettings.h"
#include "NVS.h"

// Example format: version, uint32 Info timeout LE, brightness, two enable flags.
// Main timeout is not persisted by this illustrative schema and retains its default.
// This code is NOT compiled or invoked by Stage 8.6.
esp_err_t load_example(watch_ui::Settings &out) {
    namespace store = hardware::nvs;
    store::Handle h{};
    auto err = store::open("watch_app", store::Access::read_only, h);
    if (err != ESP_OK) return err;
    uint8_t bytes[7]{};
    size_t size = sizeof(bytes);
    err = store::read_blob(h, "prefs", bytes, &size);
    store::close(h);
    if (err != ESP_OK) return err;
    if (size != sizeof(bytes) || bytes[0] != 1 || bytes[5] > 100 ||
        (bytes[6] & ~uint8_t{3})) return ESP_ERR_INVALID_RESPONSE;
    const uint32_t ms = uint32_t(bytes[1]) | (uint32_t(bytes[2]) << 8) |
        (uint32_t(bytes[3]) << 16) | (uint32_t(bytes[4]) << 24);
    if (!ms) return ESP_ERR_INVALID_RESPONSE;
    watch_ui::Settings decoded{};
    decoded.inactivity_ms = ms;
    decoded.brightness_percent = bytes[5];
    decoded.touch_wake = bool(bytes[6] & 1);
    decoded.wrist_wake = bool(bytes[6] & 2);
    out = decoded;
    return ESP_OK;
}
esp_err_t save_example(const watch_ui::Settings &s) {
    namespace store = hardware::nvs;
    if (!s.inactivity_ms || !s.main_timeout_ms || s.brightness_percent > 100) return ESP_ERR_INVALID_ARG;
    const uint32_t ms = s.inactivity_ms;
    const uint8_t bytes[]{1, uint8_t(ms), uint8_t(ms >> 8), uint8_t(ms >> 16),
        uint8_t(ms >> 24), s.brightness_percent,
        uint8_t((s.touch_wake ? 1 : 0) | (s.wrist_wake ? 2 : 0))};
    store::Handle h{};
    auto err = store::open("watch_app", store::Access::read_write, h);
    if (err != ESP_OK) return err;
    err = store::write_blob(h, "prefs", bytes, sizeof(bytes));
    if (err == ESP_OK) err = store::commit(h);
    store::close(h);
    return err; // caller reports failure; no unrelated erase
}
```

Call `hardware::nvs::is_not_found(err)` to distinguish absence from read failure; do not silently replace unknown-version or corrupted data. Neither example runs by default. The application is free to use a different approved format.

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
uint32_t last_confirmation = 0;
void check_shutdown_prompt() {
    auto s = services::power_service::get_status();
    if (s.confirmation_sequence != last_confirmation) {
        last_confirmation = s.confirmation_sequence;
        // Show user-owned confirmation screen.
    }
}
void confirmed_shutdown() {
    auto error = services::power_service::request_shutdown();
    // Show immediate refusal if error != ESP_OK.
    // Cancellation does not call request_shutdown().
}
```

Retain `last_confirmation` across UI sleeps. Subscribe to `EventType::ShutdownConfirmation` and reconcile current status after overflow/startup. Power-off request refuses VBUS/unknown power and is asynchronous. Do not wait synchronously for shutdown inside an LVGL callback.

## General rules

The user application owns screen/display policy, formatting, predefined messages, confirmation and recipient choice. MeshCore owns RF, storage and companion behavior. Service and hardware getters expose current validity, not synthetic values. Avoid long synchronous work, calls to lower-level owner-only APIs, core EventBus registry changes from UI (use WatchUI subscriptions instead), or new polling tasks. Protect user-generated export and persisted identity/data. Extended physical testing was deferred; investigate observed problems during normal use.

## Stage 8.8 reference application

The active policy is `DisplayPolicy.cpp`, with five registered screen classes and shared widget helpers in `UiBindings.cpp`. All screen instances have static lifetime in `Application.cpp`; screen class implementation files contain behavior, not separate controller instances. `get_shutdown_screen()` is the application-private accessor used by the policy. See [ApplicationFlow](ApplicationFlow.md) for actual behavior. Both page timeouts, brightness and wake options can be changed through the compatibility setter. There is no persistent application settings schema. The direct Bluetooth dependency is declared explicitly and generated C discovery remains automatic.
