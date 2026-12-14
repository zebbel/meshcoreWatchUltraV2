# Watch application cleanup

Baseline: `9c1bc8cf3b0b56bf2d822335153bbaa58a0d9ab9` (published Stage 11 code cleanup). All 17 application files and the three edited documentation files were matched to the published Git blob hashes after line-ending normalization.

## Changes

- Own all five static screen instances in `Application.cpp`; register Shutdown directly just like the other screens. Move the private accessor to `Application.h` / `Application.cpp` as `get_shutdown_screen()`. Update all policy call sites; the old internal `shutdown_screen()` accessor is removed. No framework-facing API changes.
- Remove four private forwarding refresh methods; standardize screen lifecycle and event handling while retaining all existing event subscriptions and the Info timer.
- Share Info/Main battery, charge icon and Bluetooth widget updates; preserve exact EEZ identifiers and update/read order. Pairing PIN range checks and clearing on sleep/exit stay in place; remove redundant modulo after the range check.
- Simplify shutdown phase checks and use one coherent cached display status per eligibility evaluation. Preserve explicit confirmation, charger veto, transaction progress, cancellation, timeout, failure handling and PowerService preflight.
- Simplify policy guards and BOOT branches; use a single display status snapshot in timeout checks. Keep policy, ordering, timer values, settings defaults and callback registration.
- Narrow private header dependencies, normalize formatting, remove redundant comments, and name the unchanged 20% charging brightness.
- Correct current application guide, screen ownership, and settings documentation. Historical validation sections remain historical, not claims about this update.

Handwritten application source/header lines: 1,089 before and 1,015 after. Source line reduction is not a measurement of binary size, RAM or power.

## Verification

Static source diff, registration and reference review, unchanged application source list and unchanged public settings values. No host tests, mocks, or simulated hardware tests. Native build and physical watch acceptance pending. No generated EEZ files, framework files, drivers, services, MeshCore or third-party files modified. No version increment or GitHub publication.

## Native acceptance

1. Build, flash, boot normally on battery and while charging.
2. Touch/wrist wake Info; BOOT wakes Main; Info double-tap navigates Main.
3. Info clock, battery/Bluetooth widgets, Main widgets and Charging percentage/brightness.
4. Independent Info/Main timeouts, held touch, charging detours and brightness restoration.
5. Pairing override, six-digit PIN display and clearing on sleep/exit, reconnect.
6. Shutdown open/cancel by button and BOOT, timeout, battery-only confirmation and USB refusal, return to prior page/charging/pairing.
7. Normal display sleep/wake, time settings, software reboot and messaging smoke test.

The Stage 11 GPS regression remains outstanding; no GPS code changed here.


**Later refactor:** The direct `get_shutdown_screen()` accessor described above has been superseded by screen-owned shutdown workflow and generic modal navigation. See [Shutdown workflow refactor](ShutdownWorkflow.md).
