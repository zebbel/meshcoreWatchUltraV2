# Shutdown workflow ownership refactor

Baseline: `359fe6b4dc18b449c806541613cf38c6efa67ee9` (cleanups).

## Ownership

- `Application.cpp` owns and registers all five static screen instances identically. No `get_shutdown_screen()` accessor or separate shutdown controller.
- `DisplayPolicy.cpp` owns ordinary page selection/wake/sleep/inactivity, long-POWER sequence admission, and generic modal navigation context. The long-POWER sequence remains authoritative even if an optional event is lost. No shutdown confirmation state, timer, button handling, or transaction processing is kept in policy.
- `ShutdownScreen.cpp/.h` owns the whole confirmation workflow: lifecycle, generated button callbacks, eligible status text, configurable screen-visible inactivity timeout, BOOT/Cancel, explicit confirmation request, accepted-transaction interlock, and failure/refusal recovery. All state and helpers are private; only the common `Screen` overrides are public.
- `PowerService` and all lower-level hardware/storage shutdown interlocks are unchanged. The only power-off request from the page remains the explicit eligible click on a fully visible, non-transitioning confirmation. Long POWER only selects/wakes the page.

## Framework integration

The existing WatchUI owner activity pass now invokes `Screen::on_activity(const input::Activity&)` after the global observer. The optional virtual default does nothing; only the logically selected registered screen receives it, including while asleep or transitioning, and never during a pending departure, UI shutdown hold, or display fault. It has no new deadline, wake source, event queue, periodic sampling, task or input-capture semantics. Visible event routing and timer rules are unchanged.

`navigation::requested()` returns the latest queued target or logical selection. `policy::dismiss_modal(page, timed_out)` requests the appropriate return based on the saved ordinary navigation context and current charging/pairing priority. The modal context is kept until the logical selection actually leaves it. A forced hold can cancel an uncommitted navigation request; the screen retains its workflow until `on_exit()` so a canceled return does not prematurely close it. The policy requests one existing owner activity pass to reconcile a completed return even when the panel sleeps. An open prompt that has not accepted a shutdown remains awake, including after a hold cancels a queued return; accepted transactions never request a prompt wake.

The screen owns a one-shot `TimerMode::ScreenVisible` timer using `shutdown_confirmation_timeout_ms`; the full interval starts only when the page is actually visible. Holding a valid pointer contact stops the timer, releasing/ordinary touch activity rearms it, wrist-only activity does not. Accepted shutdown stops it. Settings changes are observed on the existing owner pass. Timer admission errors are logged; Cancel and BOOT remain available if a timer cannot be allocated. No change to SD schema or settings defaults.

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
10. Check a configuration change while prompt is open and a failed recovery with the selected page not yet visible, if practically reproducible. Verify pending navigation does not leave a stale modal context after a forced hold.

The screen-owned timer starts after the fade completes; this is intentional. Specialized concurrent shutdown/recovery edge cases require target verification before release. No automatic shutdown is triggered by an inactivity timer or BOOT cancellation.
