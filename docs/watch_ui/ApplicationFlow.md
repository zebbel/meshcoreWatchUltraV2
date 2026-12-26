# Watch application flow

[Manual home](../README.md) · [Section index](README.md)

[Application source](../../watch_ui/application/ApplicationController.cpp) · [Screen registration](../../watch_ui/application/Application.cpp)

## Current pages

| Page | Purpose |
| --- | --- |
| Info | German local clock (CET/CEST), daily steps and shared indicators. |
| Main | Circular menu in EEZ order: Settings, GPS, Sleep, Messages, Contacts, Activity. Messages and Contacts are placeholders. |
| Activity | Today’s steps and rolling seven-day bar chart; RAM only. |
| Settings | Scrollable settings overview and Display, Inputs and GPS subpages. |
| GPS | Read-only acquisition mode/phase, satellites, elapsed time and UART wake lead. |
| Sleep | Enable/reset sleep measurements and view totals. |
| Sleep Guards | GPS UART and SD lock hold fractions/time. Swipe horizontally between Sleep and Sleep Guards. |
| Charging | Large battery percentage and arc; dedicated charging brightness; status indicators hidden; global Back remains available. |
| Pairing | Active pairing PIN; stays awake until pairing completes/cancels. |
| Shutdown | Explicit confirmation and battery-only eligibility; Cancel returns to previous page. |

Settings opens the EEZ page from Main; Activity opens its registered step-history controller. The generated overlay host supplies shared indicators and Back, and is not an application destination.

## Startup, wake and ordinary navigation

- Boot on battery selects Info without requesting display wake. Actual charging or active pairing requests wake.
- Touch or wrist while asleep (if enabled) wakes Info. The wake contact is consumed.
- BOOT from asleep or any requested page other than Main selects Main and wakes. BOOT again on awake Main sleeps on battery or returns to Charging while actually charging.
- Double tap on visible Info selects Main. Tap on visible Charging selects Info. Main menu selection uses the carousel's active button clicks. The carousel starts at the first EEZ slot after initialization (Settings) and preserves its selection on ordinary return or wake during the same boot.
- A held touch cancels inactivity; release or ordinary touch activity starts a full interval. Wrist activity alone does not reset an awake timeout.
- Info defaults to 5 s; ordinary other pages (including GPS, Sleep and Shutdown) default to 10 s. Actual charging and active pairing hold their own pages awake. Timeout of an interactive page sleeps on battery or returns to Charging if actually charging.
- The long POWER confirmation hint selects Shutdown when service state permits. Ordinary short POWER is disabled by the application. No shutdown occurs from navigation alone.

## Back navigation

One global Back button is available on the status overlay. Each controller owns its `on_back()` handler; the framework rejects presses while asleep, transitioning, already navigating or held for shutdown.

| Page | Back destination/action |
| --- | --- |
| Info | No action (root) |
| Main | Info |
| Activity | Main |
| Settings | Main |
| Display / Inputs / GPS settings | Settings |
| GPS | Main |
| Sleep | Main |
| Sleep Guards | Sleep |
| Charging | Info |
| Pairing | No action (pairing has priority) |
| Shutdown | Existing guarded Cancel behavior |

Settings subpages implement their own handler returning to Settings. See [Screens](Screens.md).

## Charging and pairing

Pairing has the highest ordinary-navigation priority. Completion/cancellation returns to Charging if actually charging, otherwise Info. Start of actual charging selects Charging; charging stops or USB disconnect selects Info. A fully charged battery may still be plugged in but does not keep the ordinary display awake indefinitely. The hardware USB sleep guard and shutdown authorization are independent of actual charging display policy.

## GNSS and diagnostics

Opening GPS on awake On-demand mode requests the UART stream. Leaving the page or sleeping releases the view; receiver power remains on unless configuration/fault changes. A quiet receiver is normal standby, not a search. Select GPS modes in GPS settings or from the [companion CLI](../services/GPSService.md). Sleep diagnostics are opt-in, disabled on boot; the [diagnostics guide](../services/SleepDiagnosticsService.md) explains how to measure and interpret results.

## Code map

- `Application.cpp` owns the static screen instances, global event/timer hooks, daily steps reconciliation and overlay setup.
- `ApplicationController.cpp` implements cached charging/link reconciliation, explicit wake policy, long-POWER hints, ordinary input, global timer ID 0 and keep-awake page tracking.
- `screens/*Screen.cpp` owns per-page lifecycle, subscriptions and widget bindings. Info has a one-second visible clock/steps timer; Activity refreshes through the existing owner activity pass.
- `StatusOverlay.cpp` maintains shared battery, BLE and GPS widgets and the single Back callback; Charging hides the indicators on enter and restores them on exit.
- `DailySteps.cpp`, `LocalTime.h`, `UiHelpers.h` implement [daily steps and seven-day history](DailySteps.md), local time and change-detecting widget helpers.
- `WatchSettings.cpp` and `WatchSettingsFields.inc` define persistent application preferences. See [settings](ApplicationSettings.md).
- [Shutdown workflow](ShutdownWorkflow.md) explains the independent confirmed power-off transaction.
