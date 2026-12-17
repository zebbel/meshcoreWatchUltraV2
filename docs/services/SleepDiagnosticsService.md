# SleepDiagnosticsService

Runtime, opt-in measurement of ESP32-S3 automatic light sleep. Based on
published watch HEAD `308e045` **plus GPS Low Power Polling V2 (NoTests)**.
Install V2 first if it is not already applied, then overlay this package on
the watch repository. The GPS driver here is V2 with only its PM-lock
acquisition/release calls instrumented. No generated EEZ files, tests,
application version or persisted settings are modified.

## Build

Run `idf.py reconfigure` and `idf.py build` with ESP-IDF 6.1.1. Do not delete
the saved sdkconfig. Component Kconfig selects PM_LIGHT_SLEEP_CALLBACKS;
System verifies the production PM fast path, 100 Hz tick rate and 20 ms idle
threshold are retained.

Normal setting:
- CONFIG_PM_LIGHT_SLEEP_CALLBACKS=y
- CONFIG_PM_PROFILING off
- CONFIG_ESP_TIMER_PROFILING off
- CONFIG_MESHCORE_SLEEP_DIAGNOSTICS_EXTENDED off

Optional: under **MeshCore Watch sleep diagnostics** in menuconfig, enable
**Extended SDK PM lock profiling (boot-wide overhead)**. This selects
PM_PROFILING. When returning to normal mode, clear both extended and
PM_PROFILING if the saved sdkconfig retains the latter. System checks that
they match and always requires ESP_TIMER_PROFILING off.

## Runtime semantics

- Disabled on every restart (not stored in NVS). Enable/disable requests are
  applied by the existing Main loop. Disable immediately closes the window,
  unregisters callbacks on Main and freezes measured counters. Re-enable
  continues the same session; Reset clears it.
- A window opens only for an applied, confirmed display sleeping state and a
  battery-only observation. It closes before display wake, on display fault
  or during sleeping_pending, on USB/external-power observation, on an
  unavailable power observation, or on disable. Wake/charging periods are
  excluded. Repeated eligible windows accumulate.
- Battery state is the existing cached PMU observation, with battery present,
  no normal charger indication, no USB host, no positive VBUS evidence, and
  the PMU's battery/checking classification. The checking classification
  includes absent/unavailable-code VBUS evidence while shutdown interlock is
  settling. A conservative usb_vbus guard may still be held during such a
  window; this is intentional so it can be diagnosed. Neither measurement
  eligibility nor the collector overrides the PMU guard. Physical plug/unplug
  transitions are limited by the existing PMU/USB observation latency.
- SDK entry/exit hooks are registered only when enabled. No printing or
  allocation in hooks, new task, periodic diagnostic timer, IRQ, I/O polling
  or wake source. The existing Main scheduler receives requests on enable,
  reset, explicit lock refresh and relevant boundaries. Registration uses
  a short-lived diagnostic NO_LIGHT_SLEEP lock to exclude SDK callback
  traversal during modification; it is released and deleted immediately.
  While disabled, project lock wrappers maintain reference counts with a
  short critical section. No duration timestamps outside measurement windows.
- Large SDK sample storage is allocated on demand in PSRAM, retained for
  results after disable. No dump on ordinary disabled Main passes. Explicit
  refresh may take a sample while disabled.
- A zero exit duration is a skipped call; a positive duration with no known
  wake cause is ambiguous. A positive duration with a valid wake mask is
  a known sleep/wake call. The time includes sleep entry/exit overhead; this
  is **not exact hardware residency or battery consumption**. Multiple wake
  causes are counted in all matching bins and need not sum to wake count.
  Sleep opportunities count SDK entry calls only; runnable tasks, PM
  locks and other SDK prerequisites may prevent entry altogether.

## Locks and reading results

All four project-owned PM locks are tracked individually:
`usb_vbus`, `gps_uart`, `sd-active`, `lvgl_render`. Held time is the union
of a lock's active intervals (nested acquisitions do not double count).
Acquisition counts measure 0-to-1 transitions within the window; already held
locks are timed from window start, not counted as new takes. Current active
references are live; measured held time is frozen while paused.
`no_light_sleep_held_us` is the union of the three project NO_LIGHT_SLEEP
locks; excludes CPU/APB frequency locks, SDK-owned locks and runnable work.
Individual durations can overlap; do not sum them to estimate residency.

The SDK inventory is read via `esp_pm_dump_locks` into a bounded memory
stream (no serial logging). Each row has name (SDK truncates to 15 characters),
type, arg and active reference count at the snapshot. Includes SDK/driver
PM locks, not just application locks. Sampled on enable/pause (and start with
extended profiling), reset or explicit refresh. It can change while the
display wakes; this is not a history of all locks created/deleted during
sleep. Up to 64 rows / 8192 dump bytes; incomplete snapshots or allocation
errors are marked. Project lock timings remain available after deletion.

With extended profiling, SDK counter deltas are **approximate** measurement
window totals from nearest existing Main boundary samples, rather than exact
display transition timestamps. Display wake work between transition and sample
can affect these deltas; the normal project-lock times and sleep call counters
exclude it. A duplicate name/type/arg, missed boundary, missing lock, counter
regression or incomplete delta is marked unavailable. An SDK lock deleted and
recreated with identical name between samples cannot always be identified.
Full SDK profiling has an ongoing cost even if runtime diagnostics is off,
hence normal mode is recommended. PM lock data cannot identify every runnable
task, peripheral condition or other SDK sleep veto.

## Application API

```cpp
#include "SleepDiagnosticsService.h"
namespace diag = services::sleep_diagnostics_service;
diag::set_enabled(true); // accepted request; check phase/last_error
diag::set_enabled(false); // keep results
diag::reset(); // keep current enabled state and live lock refs
auto s = diag::get_status();
auto list = diag::get_lock_list();
for (size_t i = 0; i < list.count; ++i) {
    diag::LockRow row;
    if (!diag::get_lock_row(i, list.revision, row)) break; // new snapshot; retry
    // row.name, row.type, row.arg, row.active
    // row.timing_available, row.window_held_us, row.window_acquisitions
}
diag::refresh_locks(); // asynchronous, explicit snapshot; list.pending tracks it
```

All value APIs are task-safe, not ISR-safe. No LVGL in the service.

## EEZ Studio page integration

A compiled, reusable `SleepDiagnosticsScreen` application controller is
included. No diagnostic page exists in the published EEZ export, so the
controller intentionally is not registered until you create the page and
export it. Create a scrollable page (410 x 502) with the following widgets
(or use your own names):

| Widget type | Example EEZ object name |
|---|---|
| Switch | sleep_diag_switch |
| Button | sleep_diag_reset |
| Button | sleep_diag_refresh |
| Label, wrap | sleep_diag_summary |
| Label, wrap | sleep_diag_app_locks |
| Label, wrap | sleep_diag_sdk_locks |

Use a scrolling content area for the labels, since the SDK list may be long.
The switch controls runtime collection; Reset clears the measurement;
Refresh samples current SDK lock counts. The controller refreshes on screen
entry/wake and uses bounded one-shot ScreenVisible retries while a Main
request is pending. No UI timer runs during display-off measurement.

After exporting EEZ, add to `watch_ui/application/Application.cpp`:

```cpp
#include "screens/SleepDiagnosticsScreen.h"
```

In its existing anonymous namespace:
```cpp
SleepDiagnosticsScreen sleep_diagnostics_screen;
```

In `application::init()`, before checking the existing `ok` value
(adapt names to your generated `screens.h`):
```cpp
sleep_diagnostics_screen.bind({
    objects.sleep_diag_switch,
    objects.sleep_diag_reset,
    objects.sleep_diag_refresh,
    objects.sleep_diag_summary,
    objects.sleep_diag_app_locks,
    objects.sleep_diag_sdk_locks
});
ok &= navigation::register_screen(
    SCREEN_ID_SLEEP_DIAGNOSTICS, objects.sleep_diagnostics,
    sleep_diagnostics_screen) == ESP_OK;
```

Add your chosen navigation button/menu item to EEZ and route it from its
existing application click handler using
`navigation::show(SCREEN_ID_SLEEP_DIAGNOSTICS)`. Do not change the normal
display inactivity timeout or keep this page awake.

## Suggested on-watch validation

Enable diagnostics while unplugged, let the screen time out, wait several
minutes, wake and read the results. Repeat with GPS off and GPS continuous.
Reset between comparable windows. Confirm measured elapsed time stops while
viewing results and when USB is connected. Disable and verify results remain
visible. These comparisons show CPU sleep behavior, not battery current.
