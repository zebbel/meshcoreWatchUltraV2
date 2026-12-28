# PowerService — coordinated shutdown

[Manual home](../README.md) · [Section index](README.md)

[Header](../../services/PowerService/include/PowerService.h) · [Source](../../services/PowerService/PowerService.cpp) · [PMU](../hardware/AXP2101.md) · [WatchUI](../watch_ui/WatchUI.md)

Namespace `services::power_service`. Main-owned, no permanent worker or periodic diagnostic wake. Short POWER and the 2 s hardware long IRQ confirmation hint reach WatchUI through the existing snapshot bridge. The application decides to wake the display. The application owns the confirmation screen. Only an explicit confirmed UI action or authenticated local `poweroff` / `shutdown` CLI request submits shutdown. Remote destructive commands forbidden. Independent 10 s PMU hardware power-off works without cooperation from the firmware; it is not graceful.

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

This is the conceptual transaction flow. `Off` is a physical outcome, not a software Phase enumerator; a running CPU cannot certify its own power-off. Admission checks valid battery-present/battery-only state, Startup, duplicate transactions and the absence of an active MeshCore USB suspension. A fresh PMU preflight occurs in Main before MeshCore drain, and rechecks during the transaction and at the final power-off write.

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

Wait up to 30 s for MeshCore safe preparation. Native reception can continue during drain, so traffic may prevent safe preparation. Existing commands and response/ACK windows finish; no forced packet discard or skipped dirty flush. Then 15 s peripheral cleanup deadline. Verify touch/GPS state and motion rail off, ALDO2 retained, no other owned peripheral rails on. Cached admission and continued shutdown require valid corroborated battery-only state (`external_power_possible=false`). Shutdown uses a dedicated eligibility policy rather than VINDPM alone. Main checks fresh PMU status/ADC and IRQ/host state before starting MeshCore drain, then the PMU driver checks fresh rails and power evidence again immediately before the cutoff write. Normal charger detection may be false when safety eligibility is false; do not bypass the safety check. Observe up to 1 s after request (also on ambiguous I/O failure). On failure initiate MeshCore cancel and UI/GPS/motion restore; 15 s recovery deadline; report original and recovery errors separately. No automatic retry or fallback reboot/sleep. One-shot motion work canceled, not reissued. These deadlines bound coordinator waits, not a hardware operation already blocking inside a driver. See [MeshCore power interface](../meshcore/Architecture.md).

## API

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main before Startup. |
| `void loop()` | Main transaction state machine. |
| `esp_err_t request_shutdown()` | Task-context explicit confirmed action; ESP_OK accepted only. Refuses unsafe/duplicate or USB-suspended request with ESP_ERR_INVALID_STATE. |
| `Status get_status()` | Task-safe value copy; read confirmation_sequence and transaction/phase/errors. |
| `void report_ui(uint32_t transaction, bool suspended, esp_err_t result)` | WatchUI owner acknowledgement for exact transaction; no synchronous Main/LVGL call. |

`Phase : uint8_t`: idle, draining, quiescing, poweroff_wait, recovering, failed.

### Status

| Field(s) | Meaning |
| --- | --- |
| `phase, revision, transaction` | Coordinator state, status revision, boot-local transaction. |
| `confirmation_sequence` | Observed PMU long-key confirmation hint sequence. |
| `ui_suspend_requested, battery_only` | UI hold request and cached battery-only eligibility. |
| `error, recovery_error` | Original failure and recovery result. |
| `usb_connects, usb_disconnects, invalid_power_samples` | Observed power transition/validity counters. |

### Operational status

Cached shutdown status, real power checks, safety counters and fault logs are available.

## Application use

In a WatchUI application, use `input::Activity::shutdown_confirmation_requested` to select your confirmation screen. WatchUI tracks `confirmation_sequence` internally and delivers the hint independently of optional queue delivery. Keep a fresh phase/suspension check before selecting the page. A declined prompt does not submit anything. The user must confirm before calling:

```cpp
// In affirmative callback only:
const auto error = services::power_service::request_shutdown();
// Handle immediate refusal; if accepted, inspect get_status() later.
// Do not call axp2101::power_off() from the application.
```

## Eligibility and UI

Normal shutdown cannot start during USB preparation, raw ownership under USB suspension, or USB recovery. PowerService cancels only its own shutdown-purpose MeshCore transaction. The independent physical hardware cutoff cannot be blocked by this firmware interlock.

The cached shutdown policy requires a valid battery-present observation and battery-only evidence (including qualified cold-battery evidence). A fresh PMU preflight in Main is required before drain, and fresh checks continue through the final PMU write. Native USB host, external evidence and unknown or unsettled power can veto shutdown. The unavailable ADC code is accepted only under the driver's full cold-battery corroboration policy; ordinary charger status alone does not authorize power-off. See [AXP2101](../hardware/AXP2101.md).

The application opens Shutdown on the long POWER confirmation hint, not an ordinary short POWER event. The explicit Confirm click requests shutdown. The WatchUI framework acknowledges a transaction-tagged suspension only after checking display/touch cleanup; normal application display commands cannot override a held transaction. Cancel only leaves the confirmation page, not an accepted transaction. See [Shutdown workflow](../watch_ui/ShutdownWorkflow.md).
