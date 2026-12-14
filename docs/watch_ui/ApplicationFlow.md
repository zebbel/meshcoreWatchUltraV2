# Watch application flow — Stage 8.8

This document describes the agreed watch behavior implemented in the Stage 8.8 application.

## State overview

```mermaid
flowchart TD
    Start([Boot]) --> PairingCheck{Pairing active?}
    PairingCheck -- yes --> Pairing[Show Pairing<br/>keep awake]
    PairingCheck -- no --> ChargingCheck{Actually charging?}
    ChargingCheck -- yes --> Charging[Show Charging<br/>keep awake]
    ChargingCheck -- no --> Sleep[Display sleeping]

    Sleep -->|Touch or wrist| Info[Show Info<br/>5 s timeout]
    Sleep -->|BOOT press| Main[Show Main<br/>10 s timeout]

    Info -->|Double tap| Main
    Info -->|BOOT press on battery| Sleep
    Info -->|BOOT press while charging| Charging
    Info -->|5 s timeout on battery| Sleep
    Info -->|5 s timeout while charging| Charging

    Main -->|BOOT press on battery| Sleep
    Main -->|BOOT press while charging| Charging
    Main -->|10 s timeout on battery| Sleep
    Main -->|10 s timeout while charging| Charging

    Charging -->|Tap| Info
    Charging -->|BOOT press| Main

    Pairing -->|Pairing finished + charging| Charging
    Pairing -->|Pairing finished + not charging| Info

    Any[Battery / link changes] -->|Charging starts| Charging
    Any -->|Charging stops or USB removed| Info
    Any -->|Pairing starts| Pairing
```

## Key rules

- **Pairing overrides ordinary navigation** (shutdown safety remains independent) until pairing finishes or is cancelled.
- **Actual charging** controls the Charging page and the lightning icons.
- **Startup boots dark** unless actual charging or pairing is active.
- **Touch/wrist wake goes to Info**.
- **BOOT wake goes to Main**.
- **Charging temporary detours**:
  - tap on Charging -> Info for 5 seconds, then back to Charging
  - BOOT on Charging -> Main for 10 seconds, then back to Charging
- **Bluetooth icon**:
  - hidden while off, stopping or faulted
  - gray when enabled but not connected
  - blue when connected
- **Clock format**: German local time, automatic CET/CEST, `HH:MM`

## Physical acceptance checklist (pending corrected native build)

1. Boot on battery -> display remains asleep.
2. Boot while charging -> Charging page shows and display wakes.
3. Touch/wrist from sleep -> Info page shows.
4. BOOT from sleep -> Main page shows.
5. Double tap on Info -> Main page shows.
6. BOOT on Info/Main on battery -> display sleeps.
7. BOOT on Info/Main while charging -> Charging page returns immediately.
8. Charging starts from any ordinary state -> Charging page shows and remains awake.
9. Charging stops or USB is disconnected -> Info shows for 5 seconds, then battery sleep behavior resumes.
10. Pairing start -> Pairing page overrides the current page and stays visible.
11. Pairing finish/cancel -> Charging if still charging, otherwise Info for 5 seconds.

## Code map

- `Application.cpp`: owns and registers all five static screen instances and delegates event/timer hooks. No screen instance accessor.
- `DisplayPolicy.cpp`: global page selection, cached power/BOOT reconciliation, pairing priority, gestures, ordinary inactivity timeout and shutdown entry/return navigation.
- `screens/*Screen.cpp`: per-screen lifecycle and subscriptions; Info owns a screen-visible one-second clock timer; Pairing clears its label on exit/sleep; Shutdown owns confirmation, BOOT/Cancel, timeout, eligibility, request/result and error recovery.
- `StatusOverlay.cpp`: moves the EEZ overlay page objects to the runtime LVGL top layer; updates indicators on relevant global hints and before display wake.
- `UiHelpers.h`: shared change-detecting LVGL helpers. Screen controllers and StatusOverlay own their data interpretation; the Info clock's German summer-time conversion does not change RTC or system timezone.
- `WatchSettings.h` / `WatchSettingsFields.inc`: public settings API and shared schema, including the original display/input preferences and configurable charging brightness, double tap and confirmation timeout.
- `WatchSettings.cpp`: loads settings once at startup, owns the accepted RAM values and performs explicit SD saves. See [ApplicationSettings](ApplicationSettings.md).

The actual charging rule takes precedence when fully charged while still plugged in: the ordinary Charging hold ends and Info sleeps after its timeout. A completed pairing likewise returns to Charging only if actually charging; otherwise Info. USB disconnect wakes Info even if already full.

## Compile correction verification

The first native build failed in UiBindings.cpp and DisplayPolicy.cpp. Corrected source uses the exact published API declarations and EEZ names. Host compilation and mocked application behavior: 144 assertions passed (137 battery run, 7 charging startup), with UBSan and strict warnings. CMake script fixture confirmed asset discovery and dependency/gateway declarations. Native ESP-IDF build, real rendering and physical acceptance are not verified.

## Stage 9.2 revision 6 — graceful shutdown

The user-designed EEZ screen from `b2c6a87c71a567ac4526568e02dd62a5a3acb4b9` is registered through the same ScreenManager lifecycle as Info, Main, Charging and Pairing. `screens/ShutdownScreen.cpp/.h` owns the behavior and binds these exact generated objects once during `init()`:

| Generated identifier | Role |
| --- | --- |
| `SCREEN_ID_SHUTDOWN` / `objects.shutdown` | Screen 5; normal deferred navigation |
| `objects.shutdown_confirm` | Click requests shutdown only if the page is fully visible, not transitioning, and eligible |
| `objects.shutdown_cancel` | Click cancels the prompt (not an accepted transaction) |
| `objects.shutdown_status` | Short dynamic status text: Power off watch?, Disconnect charger / or wait for detection, Shutting down..., Shutdown failed/refused |

No layout, widget creation, styling, EEZ project or generated C/H source is modified. The prior top-layer modal implementation is superseded. DisplayPolicy handles the 2 s POWER long-IRQ confirmation hint, wakes/selects Shutdown, suppresses ordinary tap/double-tap/BOOT navigation while open (BOOT cancels before confirmation), and uses the existing 30 s one-shot prompt inactivity timer. The screen does not submit anything until the explicit Power off click. The ordinary charging/pairing snapshots still reconcile while Shutdown owns navigation; cancel restores current pairing/charging priority or the previous Info/Main page and requested awake state. Timeout returns to pairing/charging or sleeps. Power off is disabled unless cached battery-only eligibility is true; Main performs fresh preflight and final checks. Both buttons are disabled during an accepted transaction, failure/refusal restores Cancel and logs details. Existing UI hold/recovery and ordinary pages are preserved. Do not hold POWER for 10 s unless emergency hardware cutoff is intentionally required. See [PowerService](../services/PowerService.md).

Host verification: actual Application.cpp, DisplayPolicy.cpp and ShutdownScreen.cpp compiled against the exact generated `screens.h` with mocked LVGL, screen lifecycle and hardware. 105 checks passed including five registrations, one-time event binding, disabled/hidden/transitioning clicks, cancel/timeout, refusal/failure/recovery, charger and pairing transitions, navigation refusal and normal navigation. Native EEZ rendering and hardware cutoff remain unverified.

Physical acceptance: open/cancel from sleeping and awake display, confirm on battery after removal, refuse while connected or ambiguous, verify normal wake/navigation/charging after cancel or failed transaction, reconnect during drain to test recovery, verify actual power-off and battery-only reboot. Native rendering and physical acceptance remain pending for revision 6.

## Stage 9.2 revision 7 — shutdown status text

No generated changes. Existing `objects.shutdown_status` shows `Power off watch?` when battery-only authorization is available, `Disconnect charger` for positive external-power evidence, `Checking power status...` for usable but unconfirmed observations, or `Power status unavailable` for unreadable/malformed power status. The existing in-progress and failure messages take precedence. `Power off` is enabled only by the existing eligibility predicate and never by the message alone. Status revisions refresh the page even when eligibility remains false. The existing Cancel/BOOT/timeout and ordinary page behavior are unchanged. Test actual label rendering on target.


Revision 7 native shutdown screen, graceful shutdown, charging protection and wall charger behavior were user-confirmed. Stage 9.3 leaves the EEZ application and generated widgets unchanged.

## Shutdown workflow ownership refactor

This supersedes the earlier policy-owned prompt timer and direct screen accessor described in the historical Stage 9.2 notes above. `DisplayPolicy` reconciles the authoritative long-POWER confirmation sequence and opens the Shutdown page. It captures previous navigation/display context before selecting Shutdown and transfers it to the screen on entry. Policy retains current charging/pairing priority. No `ShutdownScreen` instance or workflow state is exposed to it. `ShutdownScreen::on_enter()` initializes the confirmation and its screen-visible one-shot timer; `on_exit()` clears local state, and `on_sleep()` stops the timer. `on_wake()` re-evaluates power and rearms the timer only if no shutdown has been accepted. The timer begins when the screen is visible, rather than during its transition.

The selected-screen `on_activity()` hook is delivered on the existing owner pass and works even when visible-screen events are unavailable. It reconciles the transaction status, handles BOOT cancellation, and stops/rearms the timer around a held touch. A failed accepted transaction enables Cancel, wakes the selected screen if needed after the power hold ends, and restarts the configured prompt timeout. Input from the hold does not confirm or cancel a recovered transaction. Power off still requires the explicit eligible visible-screen click, followed by unchanged PowerService preflight/final checks. Both buttons stay disabled during an accepted transaction.

`policy::return_from_shutdown(context, timed_out)` requests a deferred return; the screen retains its saved page/display target and workflow until `on_exit()`. `navigation::requested()` distinguishes a queued return from the actual selected screen. Policy blocks ordinary navigation while Shutdown is requested or selected, without maintaining a separate modal flag or active-page cache. A forced hold can discard a pending return without losing screen-owned context. Cancel restores current pairing/charging priority, otherwise the previous ordinary page and requested awake state. Timeout restores pairing/charging or sleeps. No additional task, periodic polling, generated EEZ changes or PowerService modification.

Native build and physical regression for this refactor are pending. Suggested checks are recorded in [Shutdown workflow refactor](ShutdownWorkflow.md).
