# Shutdown workflow ownership refactor

Baseline: `359fe6b4dc18b449c806541613cf38c6efa67ee9` (cleanups).

## Ownership

- `Application.cpp` owns and registers all five static screen instances identically. No `get_shutdown_screen()` accessor or separate shutdown controller.
- `DisplayPolicy.cpp` owns ordinary page selection/wake/sleep/inactivity, long-POWER sequence admission, and ordinary navigation restoration. It stages the previous requested page and awake target only until ShutdownScreen enters. The long-POWER sequence remains authoritative even if an optional event is lost. No shutdown confirmation state, timer, button handling, or transaction processing is kept in policy.
- `ShutdownScreen.cpp/.h` owns the whole confirmation workflow: lifecycle, generated button callbacks, eligible status text, configurable screen-visible inactivity timeout, BOOT/Cancel, explicit confirmation request, accepted-transaction interlock, and failure/refusal recovery. It also owns the return context after entry. All state and helpers are private; only the common `Screen` overrides are public.
- `PowerService` and all lower-level hardware/storage shutdown interlocks are unchanged. The only power-off request from the page remains the explicit eligible click on a fully visible, non-transitioning confirmation. Long POWER only selects/wakes the page.

## Framework integration

The existing WatchUI owner activity pass now invokes `Screen::on_activity(const input::Activity&)` after the global observer. The optional virtual default does nothing; only the logically selected registered screen receives it, including while asleep or transitioning, and never during a pending departure, UI shutdown hold, or display fault. It has no new deadline, wake source, event queue, periodic sampling, task or input-capture semantics. Visible event routing and timer rules are unchanged.

`navigation::requested()` returns the latest queued target or logical selection. `DisplayPolicy` uses the requested and selected screen IDs directly to suppress ordinary navigation while Shutdown is opening, selected or awaiting departure. There is no separate modal flag or cached active page. Before opening Shutdown, policy stages a `ShutdownReturnContext` containing the previous requested page and display target. `ShutdownScreen::on_enter()` takes this context via `policy::take_shutdown_return()`; a missing context cannot open an actionable confirmation. Policy discards unused staged context if the navigation request was canceled. `ShutdownScreen` retains its context and workflow until `on_exit()`. `policy::return_from_shutdown(context, timed_out)` selects the return target using current charging/pairing priority and the screen-owned context. The screen does not stop its confirmation timer solely because a departure was queued; if a one-shot has expired, it rearms so a canceled return does not strand a prompt. An open prompt that has not accepted a shutdown remains awake, including after a hold cancels a queued return; accepted transactions never request a prompt wake. Ordinary inactivity is armed against the requested return page when appropriate.

The screen owns a one-shot `TimerMode::ScreenVisible` timer using `shutdown_confirmation_timeout_ms`; the full interval starts only when the page is actually visible. Holding a valid pointer contact stops the timer, releasing/ordinary touch activity rearms it, wrist-only activity does not. Accepted shutdown stops it. Changes to the confirmation timeout take effect at the next timer start; an active timer is not restarted solely by a settings change. Timer admission errors are logged; Cancel and BOOT remain available if a timer cannot be allocated. No change to SD schema or settings defaults.

Status hints and owner activity both read authoritative snapshots. Recovery observes `Phase::failed` and the changed transaction, restores Cancel, displays/logs the failure, and requests display wake if required after the hold. BOOT observed during the hold is not used to cancel a recovered page. The PowerService battery-only, USB, phase, suspension, preflight and final checks remain authoritative.

## Source review and target verification

Source baseline blob hashes and changed-file integration were checked. No host tests or simulations were created or run. Native ESP-IDF build and physical watch verification are pending; the working environment does not have the ESP-IDF toolchain. Generated EEZ sources, settings schema, application version and GitHub remain unchanged.

Suggested native/physical regression:

1. Native build, flash, startup on battery (dark) and charging (Charging page).
2. Long POWER opens the prompt from sleeping and awake Info/Main; no power-off until explicit confirmation. Release POWER before the independent emergency hardware cutoff.
3. Cancel returns to the previous requested display state; BOOT cancels without requesting power-off. A repeated long POWER does not restart an open prompt.
4. Check configured prompt timeout from an actually visible page. Held touch prevents timeout; release starts a full interval. Wrist activity alone does not reset it.
5. Cancel/timeout while charging or pairing restores the corresponding priority; otherwise timeout sleeps.
6. Confirm button stays disabled with external power, unknown power status or an ineligible transaction; label reflects checking/unavailable/disconnect.
7. On eligible battery power, confirm once: both buttons disabled, BOOT/timeout cannot cancel the accepted transaction, actual graceful power-off and battery-only restart.
8. Reconnect USB during shutdown drain to exercise safe failure/recovery, if practical: show failed status, Cancel available, confirm disabled, configured timeout resumes. Verify normal radio/BLE/display/charging after recovery. Also check immediate request refusal if naturally reproducible.
9. Confirm existing Info/Main touch/wrist/BOOT behavior, charging detours, status overlay, pairing PIN, messaging and settings save/load are unchanged.
10. Check that a timeout configuration change while the prompt is open retains the running interval until the next timer start, and check a failed recovery with the selected page not yet visible, if practically reproducible. Verify pending navigation does not discard the screen-owned return context after a forced hold, and that canceled entry cannot leave an actionable prompt.

The screen-owned timer starts after the fade completes; this is intentional. Specialized concurrent shutdown/recovery edge cases require target verification before release. No automatic shutdown is triggered by an inactivity timer or BOOT cancellation.

## Unified policy reconciliation

Baseline: `67f3d8b9cf40e17d04d9c08430936e2dc755e759`. `DisplayPolicy.cpp` now uses one `reconcile_watch_state(read_link)` function for activity, subscribed status events (including `ShutdownConfirmation` and `Overflow`), ordinary gestures, inactivity timeout, startup and shutdown return. It refreshes the battery and optionally pairing snapshot, consumes a new authoritative confirmation sequence once, and gives an admitted shutdown confirmation priority over ordinary navigation. The previous separate `update_watch_state()` and `reconcile_confirmation()` calls are removed. A true return means Shutdown is requested/selected or an ordinary navigation change; ordinary gestures and inactivity must not override either. Both event notification and existing owner activity remain enabled. No new polling, timer, task, public API or PowerService modification. The sequence is still consumed even if admission is denied, and a repeated request does not replace an open confirmation. For simultaneous ordinary charging/pairing changes and a new shutdown hint, the confirmation now wins before ordinary page selection; dismissal still uses current pairing/charging priority and saved previous navigation context.

Verification: exact baseline source and documentation blob hashes matched; static call-site and archive review only. Native build and physical checks pending. In addition to the checklist above, verify one prompt per long POWER request, ordinary navigation after dismissal, and simultaneous charger/pairing changes. No host tests or GitHub publication.

## Simplified shutdown navigation

Based on published `67f3d8b9cf40e17d04d9c08430936e2dc755e759` plus the delivered unified reconciliation and settings ownership changes. Removed `active_page`, `modal_page`, `open_modal`, `is_modal_page`, `dismiss_modal` and `reconcile_modal_navigation`. The only temporary policy-side return information is the entry handoff; the screen owns the saved page and awake state after entry. The existing screen activity hook, screen-owned timer, explicit confirmation checks and PowerService remain unchanged. No new framework API, component, timer, task, polling, settings schema or version changes.

A direct EEZ selection of Shutdown without a staged confirmation is not actionable and requests a safe ordinary return (Info if neither charging nor pairing). A valid canceled/failed prompt restores the saved page and display state, unless current pairing or charging takes priority. For a queued return that is canceled by a hold, retain screen state and the ability to cancel or time out after recovery. Physical checks: verify repeated confirmation does not replace saved context, BOOT/Cancel/timeout from awake/asleep and charging/pairing, ordinary Info/Main timeout after returning, and recovery after an interrupted return. Check direct page navigation cannot enable confirmation without a long-POWER request. Native ESP-IDF build and physical verification of this change remain pending; static source and archive review only, no host tests.
