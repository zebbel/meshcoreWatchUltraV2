# Shutdown as an ordinary page

[Manual home](../README.md) · [Section index](README.md)

## Behavior

- ApplicationController receives the authoritative long-POWER confirmation hint through `input::Activity::shutdown_confirmation_requested`, and requests Shutdown through its shared reconciliation path and the same `show()` helper as other pages. WatchUI owns sequence tracking; the optional `ShutdownConfirmation` event does not open the page a second time. Existing pairing and charger transitions have their normal priority, including when simultaneous with long POWER. No special page-entry token or navigation lock.
- ShutdownScreen is an ordinary registered page. It handles its own Confirm and Cancel buttons and power-status text. `navigation::previous()` is the last committed logical selection, not the previously requested or physically displayed page. The screen saves it on entry; Cancel requests that page, or Info if the previous ID is none, Shutdown or the overlay host. Cancel does not restore an old display power state.
- BOOT selects Main; inactivity uses the ordinary policy: on battery the display sleeps, while actually charging it returns to Charging. A held touch delays the ordinary inactivity timer. Shutdown uses `main_timeout_ms`.
- The ordinary inactivity timer tracks the page for which it was armed so direct navigation cannot carry the wrong timeout to a new page. Cancel requests an existing owner activity pass, not a new task or timer.
- PowerService owns the transaction. Only the explicit Confirm click requests shutdown; cached battery eligibility, phase, suspension, visible/nontransitioning page and fresh service/PMU checks remain authoritative. Both buttons are disabled while a locally accepted request is outstanding. Failure/refusal is shown if the screen remains selected and receives status reconciliation; there is no forced wake or navigation protection to keep a failure message visible. Reentering the page refreshes its current status. The actual service transaction is independent of page navigation.

## Framework

`navigation::previous()` is owner-only and returns `none` before the first committed logical change or off owner. Same-page requests and uncommitted/canceled selections do not modify it. The optional generic `Screen::on_activity()` remains available to other screens but ShutdownScreen does not override it.

## Verification

Physical checks:

1. Build, flash and verify normal battery/charging startup and Info/Main behavior.
2. Long POWER from awake/asleep opens Shutdown; direct EEZ navigation to Shutdown also works. No power-off without an explicit click.
3. Cancel returns to the previous selected page and keeps the current display target; Info is fallback. Repeat long POWER on the same page does not alter previous-page history.
4. BOOT selects Main. Ordinary Shutdown timeout sleeps on battery or returns to Charging when charging; touch holds and releases follow normal timeout rules. Confirm cancellation into Main uses the Main timeout.
5. Charger and pairing transitions can leave Shutdown normally. Simultaneous ordinary transitions take priority over a new confirmation hint.
6. Confirm disabled for external/unknown power; explicit eligible battery-only confirm initiates graceful shutdown; both buttons disabled while accepted. Verify safe recovery on refusal/failure if naturally reproducible; normal navigation is not blocked to show failure text.
7. Verify BLE, messaging, display, charging and settings regression. Do not hold POWER to the emergency hardware cutoff during normal confirmation testing.
