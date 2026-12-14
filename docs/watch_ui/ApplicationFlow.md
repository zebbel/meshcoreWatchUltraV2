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
- `ApplicationController.cpp`: global page selection, cached power/link reconciliation, explicit WatchUI activity flags, pairing priority, gestures, ordinary inactivity timeout and normal Shutdown page selection. Button and confirmation sequence tracking belongs to WatchUI.
- `screens/*Screen.cpp`: per-screen lifecycle and subscriptions; Info owns a screen-visible one-second clock timer; Pairing clears its label on exit/sleep; Shutdown owns Confirm/Cancel, eligibility and request/result display.
- `StatusOverlay.cpp`: moves the EEZ overlay page objects to the runtime LVGL top layer; updates indicators on relevant global hints and before display wake.
- `UiHelpers.h`: shared change-detecting LVGL helpers. Screen controllers and StatusOverlay own their data interpretation; the Info clock's German summer-time conversion does not change RTC or system timezone.
- `WatchSettings.h` / `WatchSettingsFields.inc`: public settings API and shared schema, including the original display/input preferences and configurable charging brightness and double tap.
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

The current Shutdown page is an ordinary screen; see [Shutdown workflow](ShutdownWorkflow.md). Long POWER selects it through normal navigation, Cancel uses `navigation::previous()` captured on entry, and ordinary charging/pairing/BOOT/inactivity behavior continues. Shutdown uses the Main inactivity interval and does not restore the former display awake state. The long-POWER hint arrives through `input::Activity::shutdown_confirmation_requested`, independently of the optional event and ordinary short-POWER gate. The earlier Stage 9.2 notes above are historical. PowerService authorization and hardware interlocks remain unchanged.
