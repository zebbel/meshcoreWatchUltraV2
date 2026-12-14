# Shutdown as an ordinary page

Baseline: `bbce5520d1c423267a2a592e4155f2ce3594ea26` (DisplayPolicy cleanup). This replaces the earlier modal/return-context implementations.

## Behavior

- ApplicationController receives the authoritative long-POWER confirmation hint through `input::Activity::shutdown_confirmation_requested`, and requests Shutdown through its shared reconciliation path and the same `show()` helper as other pages. WatchUI owns sequence tracking; the optional `ShutdownConfirmation` event does not open the page a second time. Existing pairing and charger transitions have their normal priority, including when simultaneous with long POWER. No special page-entry token or navigation lock.
- ShutdownScreen is an ordinary registered page. It handles its own Confirm and Cancel buttons and power-status text. `navigation::previous()` is the last committed logical selection, not the previously requested or physically displayed page. The screen saves it on entry; Cancel requests that page, or Info if the previous ID is none, Shutdown or the overlay host. Cancel does not restore an old display power state.
- BOOT and inactivity use the ordinary policy: on battery the display sleeps, while actually charging it returns to Charging. A held touch delays the ordinary inactivity timer. Shutdown uses `main_timeout_ms`; the retired `shutdown.confirmation_timeout_ms` key in existing INI files is ignored, and omitted on the next explicit save. Existing configured values for other settings remain intact.
- The ordinary inactivity timer tracks the page for which it was armed so direct navigation cannot carry the wrong timeout to a new page. Cancel requests an existing owner activity pass, not a new task or timer.
- PowerService remains unchanged. Only the explicit Confirm click requests shutdown; cached battery eligibility, phase, suspension, visible/nontransitioning page and fresh service/PMU checks remain authoritative. Both buttons are disabled while a locally accepted request is outstanding. Failure/refusal is shown if the screen remains selected and receives status reconciliation; there is no forced wake or navigation protection to keep a failure message visible. Reentering the page refreshes its current status. The actual service transaction is independent of page navigation.

## Framework

`navigation::previous()` is owner-only and returns `none` before the first committed logical change or off owner. Same-page requests and uncommitted/canceled selections do not modify it. The optional generic `Screen::on_activity()` remains available to other screens but ShutdownScreen no longer overrides it.

## Verification

The explicit input-activity refactor is based on `340dac17210b6cdee7d8de75d8adaff303c848ca`. Static source review and archive integrity checks only. Native ESP-IDF build and physical checks pending. No host tests, generated EEZ changes, PowerService changes, version increment or publication.

Physical checks:

1. Build, flash and verify normal battery/charging startup and Info/Main behavior.
2. Long POWER from awake/asleep opens Shutdown; direct EEZ navigation to Shutdown also works. No power-off without an explicit click.
3. Cancel returns to the previous selected page and keeps the current display target; Info is fallback. Repeat long POWER on the same page does not alter previous-page history.
4. BOOT and ordinary Shutdown timeout sleep on battery or return to Charging when charging; touch holds and releases follow normal timeout rules. Confirm that cancellation into Main uses the Main timeout and existing INI files load despite the retired key.
5. Charger and pairing transitions can leave Shutdown normally. Simultaneous ordinary transitions take priority over a new confirmation hint.
6. Confirm disabled for external/unknown power; explicit eligible battery-only confirm initiates graceful shutdown; both buttons disabled while accepted. Verify safe recovery on refusal/failure if naturally reproducible; normal navigation is not blocked to show failure text.
7. Verify BLE, messaging, display, charging and settings regression. Do not hold POWER to the emergency hardware cutoff during normal confirmation testing.
