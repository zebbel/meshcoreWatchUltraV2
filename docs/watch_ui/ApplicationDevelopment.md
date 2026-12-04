# Application developer guide (Stage 8)

[WatchUI](WatchUI.md) · [EEZ](EEZ.md) · [MeshCore API](../meshcore/ApplicationAPI.md) · [Services](../services/README.md)

Stage 8.1 separates user-owned code into [`watch_ui/application/`](../../watch_ui/application/). The full framework redesign is in progress; see the [living specification](../WATCH_UI_STAGE8.md). Work in `Application.cpp` and `DisplayPolicy.cpp`, not the old `WatchApplication.cpp`, generated screens or low-level owner loops. Stage 8.2 provides [global event subscriptions and on_event](Events.md). Stage 8.3 supplies the [32-slot timer API](Timers.md). Stage 8.4 provides [individual screen classes, lifecycle, screen-owned timers and subscriptions](Screens.md). Stage 8.5 adds [input, configurable gestures and source controls](Input.md). Use C++ bounded callbacks. All examples below are snippets for the existing UI owner, not a new task/entry point. Include the appropriate public header; check component dependencies when adding includes (e.g. direct pairing status from `Bluetooth.h` requires the Bluetooth component dependency if not already available). Avoid holding borrowed LVGL object pointers in other tasks.

## Which API to use

| Need | Preferred interface | Avoid |
| --- | --- | --- |
| Clock | `services::time_service::read_utc` | Direct RTC register writes |
| Battery | `hardware::axp2101::get_battery_state` | Repeated PMU I2C queries |
| Steps | `hardware::bhi260ap::get_status`, explicit refresh | Assuming count persists across reset |
| Position | `services::gps_service::get_status`, `request_position`, temporary override | Starting competing UART owner |
| Pairing screen | `hardware::bluetooth::get_status().active_pairing_pin` when a current passkey exists | Logging the passkey or treating an old PIN as current |
| Display power / brightness | `watch_ui::display::wake/sleep/set_brightness/get_status` | Direct CO5300 power/gate |
| Normal timeout and wake policy | `application/DisplayPolicy.cpp`; old `watch_ui::get_settings/set_settings` compatibility adapter | Hardcoded framework policy |
| Touch | [Input.h](../../watch_ui/watch_ui/include/Input.h), raw/gesture subscriptions, native LVGL events | Competing CST9217 mode control |
| Contacts, node state | `meshcore::get_application_status`, revision getters | Reading internal runtime pointers |
| Messaging | `send_private_message` / `send_channel_message` + result ledger | Direct radio or BLE packet send |
| Shutdown | `power_service::get_status/request_shutdown` | PMU direct power_off |

## Where to write your code now

| File | Ownership and purpose |
|---|---|
| `application/Application.cpp` | Your startup and content hooks. Explicitly decides whether to wake at startup. |
| `application/DisplayPolicy.cpp` | Your ordinary wake, sleep, timeout, brightness and source policy. Initial behavior migrated from Stage 7. |
| `application/Application.h` | Global event/timer callbacks and temporary default-policy input hooks. |
| `application/sources.cmake` | Explicit user application source list, included by existing WatchUI component. |
| `application/screens/` | Your Main, Charging, Pairing and future individual screen classes. |
| `watch_ui/watch_ui/include/Screen.h`, `Navigation.h` | Static registration, lifecycle, selection, screen timer/subscription interfaces. |
| `watch_ui/watch_ui/include/Display.h` | Framework display commands and cached status; no normal display policy. |

The old `WatchApplication.cpp` is an uncompiled compatibility path; its empty hooks have moved. `WatchApplication.h` remains a compatibility declaration. The application is still part of the existing WatchUI component; do not create a second UI task or independent ESP-IDF component with circular dependencies.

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
        policy::init();           // apply user-owned defaults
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

`display::wake()` and `sleep()` are deferred, owner-only commands. For example, an EEZ action can request sleep by calling `watch_ui::display::sleep()`; the controller safely suspends rendering after the callback returns. `get_status()` distinguishes requested target from actual applied state. The supplied `DisplayPolicy.cpp` still implements USB stay-awake and other original defaults: change that application policy if you want to sleep while charging, ignore keys or change the inactivity behavior. The controller does not override your normal policy. `input::set_touch_wake_enabled()` changes off-screen scan mode only, not the decision to illuminate the display. Use `input::set_source_enabled` for independent touch/wrist/ordinary button gates; wrist leaves steps unchanged. Return true from a raw press handler to capture the contact before widgets. See [Input](Input.md).

To boot dark, remove the explicit startup wake request and adjust application wake policy (e.g. the initial USB rule). Select a different existing EEZ screen using `navigation::show(id)` or native EEZ `loadScreen()` on the owner. Both use the same deferred lifecycle gateway. Select while asleep without waking, or explicitly call `display::wake()` as policy. Retain the three static registrations when editing the delivered `application::init()`; see [Screens](Screens.md) for a screen class example. The temporary `PolicyInput` and applied-state hooks are documented in [WatchUI](WatchUI.md); use the new typed event API for optional notifications; the loss-resistant default policy/accepted-pointer bridge stays until its later migration. Cache previous values, update widgets only on meaningful changes, and keep memory bounded. There is no compulsory application tick. Explicit timers control recurring work; eligible Always timers can run asleep. Refresh from current snapshots on wake. No standalone background animation/task. Subscribed events can execute while asleep; do not assume event receipt wakes the display. See [Events](Events.md) for examples and all available event types.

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
