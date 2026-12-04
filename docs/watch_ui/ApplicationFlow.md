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

- `Application.cpp`: registers all four screens, delegates event/timer hooks.
- `DisplayPolicy.cpp`: global page selection, cached power/BOOT reconciliation, pairing priority, gestures and timeout.
- `screens/*Screen.cpp`: per-screen enter/wake and event subscriptions; Info owns a screen-visible one-second clock timer; Pairing clears its label on exit/sleep.
- `UiBindings.cpp`: reads actual public snapshots and changes widgets only when values differ; German summer-time conversion does not change RTC or system timezone.
- `WatchSettings.h`: compatible volatile Info timeout (default 5 s), brightness and wake flags; Main uses 10 s.

The actual charging rule takes precedence when fully charged while still plugged in: the ordinary Charging hold ends and Info sleeps after its timeout. A completed pairing likewise returns to Charging only if actually charging; otherwise Info. USB disconnect wakes Info even if already full.

## Compile correction verification

The first native build failed in UiBindings.cpp and DisplayPolicy.cpp. Corrected source uses the exact published API declarations and EEZ names. Host compilation and mocked application behavior: 144 assertions passed (137 battery run, 7 charging startup), with UBSan and strict warnings. CMake script fixture confirmed asset discovery and dependency/gateway declarations. Native ESP-IDF build, real rendering and physical acceptance are not verified.
