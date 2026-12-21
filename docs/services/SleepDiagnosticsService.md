# SleepDiagnosticsService — sleep measurements

[Manual home](../README.md) · [Section index](README.md)

[Header](../../services/SleepDiagnosticsService/include/SleepDiagnosticsService.h) · [Source](../../services/SleepDiagnosticsService/SleepDiagnosticsService.cpp) · [Project locks](../core/PowerLockDiagnostics.md) · [System](../hardware/System.md)

Namespace `services::sleep_diagnostics_service`. Optional runtime measurement, disabled on every boot. No separate task, periodic diagnostic timer, SDK lock inventory or SDK PM/esp_timer profiling. `CONFIG_PM_LIGHT_SLEEP_CALLBACKS=y` is required. The service registers/unregisters SDK enter/exit callbacks in Main under a short-lived no-light-sleep control lock, and reports registration errors. Callback processing uses bounded counters under a critical section; no logging or hardware I/O there.

## Use on the watch

Open **Main → Sleep**. Use the enable switch, leave the display to sleep on battery, then wake and return to the screen. The page shows known sleep percentage, measured time, known sleep-call time, time outside known sleep and number of measurement windows. Reset clears the totals, not the enable setting. A horizontal swipe opens Sleep Guards, which displays GPS UART and SD hold times and percentages of the measuring windows. A horizontal swipe there returns to Sleep. Values refresh on entry/wake (and reset for Sleep); no periodic sampling is needed. The service may be disabled again using the switch.

## Measurement eligibility

A window opens only when enabled, callbacks registered successfully, WatchUI confirms display asleep and the cached battery/host evidence qualifies as battery-only. It closes before display wake, on loss of eligible power evidence, on disable or on callback fault. Main reads cached PMU/USB state in its normal pass. A valid battery-present sample classified battery or checking, with neither native USB host nor observed external power/charger connection, qualifies for measurement. This is intentionally separate from the conservative automatic-sleep guard and is **not** shutdown authorization. A held project lock can prevent sleep while the window continues measuring.

`Phase`: disabled, starting, display_on, external_power, power_unknown, measuring, fault. Multiple eligible windows accumulate until reset. Disabled totals remain readable; a fully disabled service performs no cached PMU read or timing sample in its loop.

## Reading the status

| Field(s) | Meaning |
| --- | --- |
| `enabled, callbacks_registered, phase, last_error` | Requested state, applied registration and fault/eligibility status. |
| `display_asleep, battery_only, windows` | Last confirmed display and cached power observation, number of windows. |
| `measured_us` | Total eligible wall time (includes current open window). |
| `known_sleep_us, known_wakes` | Positive SDK sleep-call elapsed times with known wake cause and count; includes sleep transitions, not exact silicon residency. |
| `ambiguous_us, ambiguous` | Positive elapsed time without known wake cause and count. |
| `skipped` | Non-positive elapsed exit count. |
| `opportunities, expected_us` | Count and positive expected duration of SDK enter-hook invocations within windows. Not all theoretical sleep opportunities; PM locks or runnable tasks may suppress the hook. |
| `longest_sleep_us, shortest_sleep_us` | Maximum/minimum known positive duration (0 before any). |
| `timer, gpio, bluetooth, usb, uart, other, multiple` | Wake cause counts from bit masks; several counters may increment for one wake. |
| `lt10ms, lt50ms, lt100ms, lt500ms, ge500ms` | Disjoint known-wake duration buckets: <10, 10–<50, 50–<100, 100–<500, ≥500 ms. |
| `consistent` | Known and ambiguous time do not exceed measured time in aggregate. |
| `application_locks` | Live project reference counts plus measured lock durations/acquisitions. |

Compute known sleep fraction only for nonzero measured time and a consistent result. Outside known sleep = measured time minus known sleep (includes ambiguous time). This does not identify all awake causes; do not infer battery consumption from it. The per-lock fractions may overlap; only the union of no-light-sleep lock times is additive across time. See [PowerLockDiagnostics](../core/PowerLockDiagnostics.md).

## API and ownership

| Signature | Contract |
| --- | --- |
| `void init()` | Main, initializes disabled. |
| `void loop()` | Main existing service pass; registers callbacks and reconciles cached eligibility. |
| `esp_err_t set_enabled(bool enabled)` | Task-safe request; success means accepted; Main applies callback registration. Repeating after an error allows retry. |
| `esp_err_t reset()` | Task-safe reset, preserves requested state, display/power observation and actual lock references. An open window restarts at reset. |
| `Status get_status()` | Task-safe copied totals including active window. |
| `void observe_display(bool asleep)` | WatchUI framework: confirmed sleep / before wake; not a user measurement control. |

Application controllers: [SleepScreen.cpp](../../watch_ui/application/screens/SleepScreen.cpp) and [SleepGuardScreen.cpp](../../watch_ui/application/screens/SleepGuardScreen.cpp). Use the service rather than direct SDK callback registration in a screen.
