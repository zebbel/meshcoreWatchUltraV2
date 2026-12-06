# PowerService — coordinated shutdown and diagnostics

[Services](README.md) · [Header](../../services/PowerService/include/PowerService.h) · [Source](../../services/PowerService/PowerService.cpp) · [PMU](../hardware/AXP2101.md) · [WatchUI](../watch_ui/WatchUI.md)

Namespace `services::power_service`. Main-owned, no permanent worker or periodic diagnostic wake. Short POWER and the 2 s hardware long IRQ confirmation hint reach WatchUI through the existing snapshot bridge. The Stage 8.1 initial application decides to wake the display; the framework no longer hardcodes this normal wake policy. The application owns the confirmation screen. Only an explicit confirmed UI action or authenticated local `poweroff` / `shutdown` CLI request submits shutdown. Remote destructive commands forbidden. Independent 10 s PMU hardware power-off works without cooperation from the firmware; it is not graceful. Register readback observed; physical cutoff deferred.

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Draining: accepted battery-only request
    Draining --> Quiescing: MeshCore prepared
    Draining --> Recovering: error / deadline / VBUS
    Quiescing --> PoweroffWait: all owners quiescent and PMU request
    Quiescing --> Recovering: error / deadline / VBUS
    PoweroffWait --> Off: physical power removed
    PoweroffWait --> Recovering: CPU still running after observation window
    Recovering --> Failed: recovery finishes or times out
    Failed --> Draining: new explicitly confirmed request if allowed
```

This is the conceptual transaction flow. `Off` is a physical outcome, not a software Phase enumerator; a running CPU cannot certify its own power-off. Admission checks valid battery-present/battery-only state, Startup and duplicate transactions. Revision 6 adds a fresh PMU preflight in Main before MeshCore drain, and rechecks during the transaction and at the final power-off write.

## Shutdown flow

```mermaid
sequenceDiagram
    participant U as WatchUI / confirmation
    participant P as PowerService Main
    participant M as MeshCore
    participant G as GPS and Time services
    participant H as Touch / motion / PMU
    U->>P: request_shutdown after confirmation
    P->>M: begin(deadline)
    M->>M: Freeze admission, drain and flush, stop RF/BLE
    M-->>P: Quiescent status
    P->>G: Suspend own GNSS consumers
    P->>U: Transaction-tagged UI suspend request
    U->>U: Suspend LVGL and sleep panel
    U-->>P: Report transaction result
    P->>H: Verify touch asleep; disable motion and haptic
    P->>H: Fresh battery and rail checks; PMU power-off
    Note over P,H: If request fails or CPU remains running, recover owners
```

Wait up to 30 s for MeshCore safe preparation. Native reception can continue during drain, so traffic may prevent safe preparation. Existing commands and response/ACK windows finish; no forced packet discard or skipped dirty flush. Then 15 s peripheral cleanup deadline. Verify touch/GPS state and motion rail off, ALDO2 retained, no other owned peripheral rails on. Cached admission and continued shutdown require valid corroborated battery-only state (`external_power_possible=false`). Revision 6 uses a dedicated shutdown eligibility policy rather than VINDPM alone. Main checks fresh PMU status/ADC and IRQ/host state before starting MeshCore drain, then the PMU driver checks fresh rails and power evidence again immediately before the cutoff write. Normal charger detection may be false when safety eligibility is false; do not bypass the safety check. Observe up to 1 s after request (also on ambiguous I/O failure). On failure initiate MeshCore cancel and UI/GPS/motion restore; 15 s recovery deadline; report original and recovery errors separately. No automatic retry or fallback reboot/sleep. One-shot motion work canceled, not reissued. These deadlines bound coordinator waits, not a hardware operation already blocking inside a driver. See [MeshCore power interface](../meshcore/Architecture.md).

## API

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main before Startup. |
| `void loop()` | Main transaction state machine. |
| `esp_err_t request_shutdown()` | Task-context explicit confirmed action; ESP_OK accepted only. Refuses unsafe/duplicate request with ESP_ERR_INVALID_STATE. |
| `Status get_status()` | Task-safe value copy; read confirmation_sequence and transaction/phase/errors. |
| `void report_ui(uint32_t transaction, bool suspended, esp_err_t result)` | WatchUI owner acknowledgement for exact transaction; no synchronous Main/LVGL call. |
| `Diagnostics get_diagnostics()` | On-demand battery, shutdown and memory snapshot; not a current/residency measurement. |
| `esp_err_t dump_pm_locks(FILE *stream)` | On-demand SDK power lock dump to caller stream; do not call from ISR or every UI tick. |

`Phase : uint8_t`: idle, draining, quiescing, poweroff_wait, recovering, failed.

### Status

| Field(s) | Meaning |
| --- | --- |
| `phase, revision, transaction` | Coordinator state, status revision, boot-local transaction. |
| `confirmation_sequence` | Observed PMU long-key confirmation hint sequence. |
| `ui_suspend_requested, battery_only` | UI hold request and cached battery-only eligibility. |
| `error, recovery_error` | Original failure and recovery result. |
| `usb_connects, usb_disconnects, invalid_power_samples` | Observed power transition/validity counters. |

### Diagnostics

| Field(s) | Meaning |
| --- | --- |
| `shutdown` | Status snapshot. |
| `battery_valid, battery_present, vbus, charging` | Cached power validity and state; `vbus` is the normal charger indication. USB transition counters track this normal indication, not physical cable events. |
| `external_power_possible` | Conservative safety indication, meaningful with `battery_valid`. |
| `voltage_valid, percentage_valid, voltage_mv, percentage` | Validity and battery measurements. |
| `battery_sample_us` | Monotonic sample time. |
| `internal_free, internal_largest, psram_free` | Bytes of current heap and largest internal block. |

## Application use

Compare `confirmation_sequence` against the last handled sequence during subscribed confirmation events and startup/overflow reconciliation and select your confirmation screen. A declined prompt does not submit anything. The user must confirm before calling:

```cpp
// In affirmative callback only:
const auto error = services::power_service::request_shutdown();
// Handle immediate refusal; if accepted, inspect get_status() later.
// Do not call axp2101::power_off() from the application.
```

Extended physical shutdown, USB, power-on and recovery checks were deferred by user. No new tests required for documentation. [Historical design](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/PowerService.md).

### Stage 8.1 display ownership

The controller still forces UI, panel and touch suspension for an exact shutdown transaction and rejects ordinary display commands during pending or active suspension. The ordinary application target is canceled; recovery restores the prior applied awake/asleep state where possible and reports the original transaction. After recovery, the user application decides any ordinary USB or input-driven wake. No PowerService implementation, PMU safety interlock, CPU policy or shutdown deadline changed. See [WatchUI](../watch_ui/WatchUI.md).


### Stage 8.2 UI notifications

Subscribe to `EventType::ShutdownConfirmation` for the observed confirmation sequence and `EventType::PowerStatusChanged` for current PowerService revision hints. They do not submit shutdown. The existing default snapshot policy remains loss-resistant. Optional UI event delivery is suspended/discarded during the exact-transaction forced UI hold, with reconciliation after recovery; the existing synchronous display-policy hook and transaction acknowledgements remain independent. See [WatchUI events](../watch_ui/Events.md).

### Stage 8.3 timer integration

All normal timer callbacks, including Always, suspend during the forced UI hold. Registered timers rearm at full intervals when eligible again after recovery; the default application cancels/recreates its inactivity timer on applied display transitions. Pending safety requests are checked between callbacks. No PowerService implementation or deadline changes. See [Timers](../watch_ui/Timers.md).

### Stage 8.4 screen integration

UI hold also cancels pending navigation, disables screen recipient delivery and suspends the same 32-slot timer pool regardless of owner/mode. Selected screen receives `on_sleep` on forced suspension of an awake display. Recovery preserves logical selection and prior applied power, completes any outstanding generated transition while blank and reports the exact transaction. A newly observed suspend request during blank wake aborts show and returns the panel to sleep before the normal hold processing. No service or PMU source changes. See [Screens](../watch_ui/Screens.md).

## Stage 9.2 revision 6 — application confirmation and fresh interlock

Long POWER (2 s, release before the independent 10 s cutoff) selects the user-designed EEZ Shutdown page and wakes the display. `ShutdownScreen` binds the generated Power off and Cancel buttons and status label once during screen registration. Only a click on the visible, eligible page requests shutdown; Cancel, BOOT or 30 s inactivity dismisses it without a request. Short POWER remains disabled for ordinary navigation. During the explicit prompt, charging/pairing snapshots continue to reconcile without replacing the page. On cancellation the application restores normal pairing/charging priority, otherwise the previous ordinary page/display target; on timeout it returns to pairing/charging or sleeps. Accepted shutdown disables both buttons; failure/refusal re-enables Cancel. The screen controller uses the existing owner timer through DisplayPolicy and the existing snapshot/event reconciliation. No generated EEZ file is modified. No repeated cutoff attempts or new worker.

The cached `external_power_possible` now denotes a conservative shutdown veto, independent of the normal charging indication and sleep guard. Confirmed removal plus fresh absent ADC/discharge evidence may permit shutdown despite VINDPM; insertion, positive host/input evidence, invalid status/ADC, unserviced IRQ or ambiguous state must veto. Cold-boot corroboration allows light sleep, but does not permit cutoff with VINDPM set and only an unavailable ADC reading; complete a USB connect/disconnect cycle to establish removal. `validate_shutdown_power()` is Main-only under the PMU mutex before MeshCore drain. `power_off()` is Main-only after quiescence. It verifies the existing rail mask, reads configuration, then checks fresh status/ADC and uncleared IRQ flags, latched/pending IRQ work, IRQ line/rearm and live SDK host presence before issuing register 0x10 bit 0. No flags are acknowledged by these checks. All reads and the final write are serialized; a physical transition after the final check cannot be ruled out. No PMU charging limits, power-key configuration or deadlines are changed. See [AXP2101](../hardware/AXP2101.md).

## Stage 9.2 revision 7 — shutdown eligibility and explanations

Revision 6's cold-boot cutoff veto is superseded. `cold_battery` now authorizes shutdown with a successful empirical unavailable ADC code as well as a valid low reading, provided every existing absent-input and evidence check succeeds. Fresh preflight and final checks remain separate and unchanged. Cached authorization remains `battery_only`; the new `Status::shutdown_power` enum (unavailable, checking, external, battery) is purely descriptive and changes publish a new status revision even when `battery_only` remains false. The shutdown page uses this snapshot to distinguish actual positive external-power evidence from missing/ambiguous readings. A contradictory cached description never enables shutdown. No change to drain, quiescence, recovery or the final rail/IRQ/host checks.


Revision 7 native graceful shutdown and charging veto were user-confirmed. Standalone charging worked. No change to shutdown coordinator in Stage 9.3; no exhaustive physical insertion-during-drain trace supplied.
