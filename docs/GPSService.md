# GPSService — Stage 5.1–5.4

Application acquisition and public position policy in Services, separate from the existing MIA-M10Q hardware worker and TimeService. Implemented locally on the user-published 4.7 baseline `bce0a6a`. 5.1–5.3 ordinary ESP-IDF startups confirmed; 5.4 target build pending. Physical GNSS operation deferred by user because reception is unavailable at the PC. Stage 4.8 was skipped by user decision. No automatic advertisements or position broadcasts.

## Ownership and scheduling

`services/GPSService` is an explicitly registered ESP-IDF component. Main initializes it before Startup release. The Services loop retains the companion time bridge and TimeService pass, then forwards changes in saved GPS policy and calls `gps_service::loop()`. GPSService uses the named hardware consumer `GPSService`; TimeService continues to own `TimeService`. First/last ownership and all physical UART/PMU control remain in [MIA_M10Q](MIA_M10Q.md). No new permanent worker is created. No driver calls in a critical section or EventBus callback. Last release may block Main within the existing bounded hardware shutdown API.

| Configuration | Behavior |
|---|---|
| `enabled=false` | Disabled; no configured acquisition. Retained cleanup or explicit temporary requests are still serviced. |
| `enabled=true`, interval 1..86400 seconds | Periodic; accept a fresh valid position or time out after 120 s, release own request and schedule next attempt after interval. |
| `enabled=true`, interval 0 | Continuous; keep own request through fix acquisition/loss until disable, mode change or receiver fault. Fault retry after 300 s. |

Default disabled, interval 300 s. From 5.3 the configured enable and interval come from persistent MeshCore node settings when the SD dataset becomes available. Interval validation is strict; no clipping. Periodic delay is measured from end of attempt/cleanup, not start. Continuous has no no-fix cutoff. Retry retained release after 5 s; never request again until cleanup succeeds or own request is known absent. Configuration changes affecting active periodic policy or effective mode cancel and restart after cleanup. Changes leaving effective continuous mode unchanged do not unnecessarily release the receiver. Unchanged settings are no-ops. No time-service request/release or RTC policy changes.

Use monotonic absolute deadlines, re-registered in each Main loop. Fresh driver observations/state transitions already wake Main. Schedule only acquisition, retry, cleanup and current position freshness/expiry boundaries. Disabled idle operation without a position or cleanup adds no deadline. Reading cached driver snapshots on normal Main passes does not access UART/I2C or start the receiver. A fresh valid position from another owner is acceptable; UTC-only fixes do not satisfy position acquisition.

## Public acquisition API

```cpp
#include "GPSService.h"
namespace gps = services::gps_service;
gps::configure({true, 300});  // runtime policy submission (normally the Services bridge)
// gps::configure({true, 0}); // continuous configured acquisition
// gps::configure({false, 300}); // disable configured acquisition
// gps::request_position(); // one-shot even when configured acquisition is disabled
// gps::start_continuous(); // temporary continuous UI override
// gps::stop_continuous(); // clear only that override
const auto status = gps::get_status();
```

All commands are task-context only, after initialization. `configure()` is the runtime-only policy interface, not a persistent settings writer. In production the Main Services bridge supplies the persisted enable/interval pair; use the companion controls below for ordinary configured acquisition. A direct runtime-only configure submission may be superseded on the next change of saved GPS policy or dataset availability. Do not use it as an independent persistent settings authority. The future UI normally uses temporary requests or the existing owner settings interface for persistent changes. `ESP_OK` means queued for Main, not acquired/powered. Invalid interval returns `ESP_ERR_INVALID_ARG`; before init commands return `ESP_ERR_INVALID_STATE`. May be queued before Startup release, but no receiver request before the barrier. Configure and temporary continuous mailboxes are independently latest-wins; one-shot requests coalesce. No command-result ledger: observe applied config/revision, effective mode, phase, counters and errors.

`mode` is configured mode; `effective_mode` includes temporary requests. One-shot starts an immediate bounded acquisition when idle, reuses an in-progress periodic attempt and clears on success/failure; in continuous mode it needs no separate acquisition or timeout. When a one-shot completes in disabled mode, acquisition stops. No periodic retry for a failed one-shot in disabled mode. Temporary continuous has precedence over periodic/disabled configuration and does not change it. One single UI override, idempotent start/stop, not a reference-counted registry for multiple applications. Stopping it restores configured policy, not necessarily physical GPS off. An explicit temporary request is not canceled by a phone/configuration disable; close the UI override to release it. Transition back to periodic starts an immediate ordinary attempt. All acquisition requests share one GPSService hardware consumer. No persistence of temporary state.

Status is a synchronized value copy. Phases: disabled, waiting, acquiring, tracking, releasing. `owns_receiver` refers only to the GPSService request. Receiver state, known power, configuration, satellites used, latest fix, generation, total consumers and receiver/cleanup errors are separately sampled. `attempts`, `acquisitions_with_fix` (once per accepted request), `acquisition_failures`, `timeouts`, `receiver_faults` and acquisition/release errors retain 5.1 meanings. Configuration cancellation does not count as failure. `last_fix_us` is historical GPSService acquisition time, not the public position validity. Negative absent timestamps/deadlines are monotonic microseconds.

## Position cache and age

`Status.position` is the latest **observed** fresh valid driver position, copied by Main before last release and reclassified against the driver state afterward. It includes fix type, satellite count at sample, altitude validity, latitude/longitude (1e-7 degrees), MSL altitude and accuracies (mm), speed and speed accuracy (mm/s), heading and heading accuracy (1e-5 degrees; course over ground, not compass heading). Driver validation remains authoritative; altitude must only be used when `altitude_valid`. Historical fields retain their original values even after expiry; do not treat zeros as a valid position without checking state. `received_at_us` is original local monotonic UBX completion time, not UTC or exact satellite epoch. `age_us` is recomputed at read time, -1 absent/invalid. `revision` changes for each newly observed timestamp; re-reading the same cached sample never updates age origin or revision. No persisted coordinates or position logging.

| `PositionState` | Meaning |
|---|---|
| unavailable | No accepted observation this boot. |
| live | Last observed receiver position was current and age is strictly below 3 s. |
| cached | Not live, effective mode not continuous, age strictly below twice configured interval (fallback 300 s interval when configured interval is zero and not continuous). |
| stale | Last observation no longer meets the above eligibility conditions; historical only. |

Periodic cache at 300 s interval is valid for less than 600 s from the original sample, including after GPS release or unsuccessful reacquisition. Disabling configured GPS stops configured acquisition but does not erase the cache or grant/revoke sharing permission. Temporary continuous requires a live fix while active; after exit the normal cache age policy applies. A fresh position from an independent TimeService acquisition may be observed and displayed even when configured GPS is disabled. A TimeService-only session that ends before the GPSService Main pass may not be observed. No stale driver sample is promoted to a new fix. On reboot the cache is empty.

A getter only copies the last Main publication under the service lock and derives current age/validity outside it. A physical state change can precede the next publication; it is not an instantaneous hardware measurement. Freshness limits are checked even if the notification or Main deadline was missed. For live positions, schedule the 3 s boundary; for cached positions, schedule actual expiry. No fixed-rate polling timer. Consumers display age and state; stale is never an eligible share position. Sharing still requires the separate MeshCore sharing permission and selected source. 5.4 uses this cache through the Services position callback described below.

## Event integration

The existing EventBus adds `events::GpsStatusChanged{uint32_t revision}` and activates the already declared `GpsFixAcquired{}` and `GpsFixLost{}` types. `Status.status_revision` increments once per relevant coalesced Main publication (configuration, effective mode, ownership, phase, acquisition outcome, receiver state/error/fix type or position state). A normal new position or satellite/signal sample alone does not generate a status event; use position revision and normal UI refresh. Fix hints indicate transitions of **usable service position** (live or cached vs stale/unavailable), not physical receiver power or each navigation sample. A periodic fix that immediately releases the receiver can produce a cached usable position directly. No coordinates in events. Publish snapshot before events; count `status_event_drops` and `fix_event_drops`, saturating, no event replay. Read current snapshot on activation/resume/hints and ordinary refresh; do not assume every revision is delivered. See [EVENTBUS](EVENTBUS.md).

## Scope and evidence

5.1–5.2 configuration was RAM-only. 5.3 extends the owner settings file and companion configuration; it leaves the existing driver, TimeService, native MeshCore algorithms, position callback, sharing permission and NVS formats unchanged. 5.4 connects eligible positions to ordinary advertisements/telemetry without waiting for a fix or transmitting automatically. Continuous GPS can increase consumption; actual sleep/power optimization is Stage 6.

5.1 ordinary target startup: build 3 December 2026 08:04:53, ELF `30a14ca78`, GPSService disabled, valid RTC, successful identity/SD/radio/BLE startup, ready at 2.319 s. See [production baseline](MeshCoreProductionBaseline.md). No physical GPS acquisition was observed. 5.2 compiled with C++17 strict warnings and ASan/UBSan using the actual GPSService source, actual EventBus implementation and simulated hardware, SDK and scheduler. Six focused scenarios (202 assertions, including queue-fill assertions) passed: cache retention/expiry, continuous validity/no per-sample events, one-shot/override configuration, independent shared ownership, EventBus overflow/recovery and restoring periodic policy. Seven 5.1 acquisition scenarios (81 assertions) reran with expected snapshot/deadline differences, all passed. These are host simulations, not physical target tests. No checker or external harness included. 5.2 ordinary target build and startup were confirmed: ELF `fbf16f9ed`, ready at 2.290 s; no physical acquisition observed. See [production baseline](MeshCoreProductionBaseline.md). No broad repeat of Stage 4 tests is required.

## Persistent acquisition configuration (5.3)

The single MeshCore owner stores `NodeSettings.gps_enabled` and `gps_interval_seconds`. Both default to disabled / 300 s, including when reading old settings versions. Separate fields `gps_source` and `share_position` retain their existing meanings. No automatic RF or position broadcasts.

The Services coordinator reads the existing synchronized `get_settings()` value copy during ordinary Main passes after the Startup barrier, forwards only changed enable/interval pairs (or dataset availability transitions) to the GPSService mailbox, then executes its normal loop. No additional poll timer, task, callback into hardware from the owner or dependence on receiving a particular EventBus hint. Unrelated settings updates do not restart acquisition. Unavailable settings disable the configured mode; temporary UI and TimeService requests retain their independent lifetimes. `gps_service::configure()` is runtime-only; the persistent owner is authoritative for ordinary configuration and the bridge reapplies a changed saved pair. Configuration response success acknowledges the owner RAM update, not a fix, receiver-power confirmation or completed SD write.

### Companion custom variables

For app target version >=14, command 40 returns response 21 followed by ASCII `gps:0,gps_interval:300,gps_source:0` (example defaults, no trailing NUL). `gps` denotes configured enable, not physical rail state. Command 41 accepts ASCII `gps:0`/`gps:1`, `gps_interval:0`..`gps_interval:86400` (unsigned decimal, one to five digits), and `gps_source:0`/`gps_source:1`; optional single terminal NUL accepted. Invalid values, signs, decimals, embedded NUL, trailing junk and out-of-range intervals are rejected. Zero means continuous when enabled; otherwise seconds between completed attempts and the next acquisition. Selection and sharing remain independent. Prior app targets retain their historical `gps` source-selection alias and short response; explicit `gps_interval` and `gps_source` writes also work for them. The authenticated local CLI below controls actual acquisition for all app targets. Client settings UI availability depends on the client; the official phone app's interval field has not been confirmed. Do not assume every client exposes these variables or the local CLI.

### Authenticated local companion CLI (command 66)

Use a client exposing the connected device's **local** CLI, not a repeater's remote CLI. Configure the interval before enabling to avoid unnecessary mode changes:

```text
get gps
get gps.interval
set gps.interval 300
gps on
```

`get gps` reports `> on` or `> off`; `get gps.interval` reports the saved value in seconds. To run continuously, `set gps.interval 0` then `gps on`. To stop configured acquisition, `gps off`. The command does not change source or sharing, erase the position cache, cancel explicit UI requests or stop TimeService. `set gps.interval 300` is valid while disabled and preserves enable state. Remote CLI rejects all these GPS commands; authentication and existing protocol dispatch gates are unchanged. Commands use the same validated settings update as custom variables.

### Persistence and practical operation

[MeshCoreStorage](MeshCoreStorage.md) defines the backward-compatible v4 reader and new 124-byte file. Existing versions 1–3 load without rewrite or erasure; normal dirty settings saves write v4. Do not reboot immediately after `OK` if testing durability: wait for the successful ordinary SD batch (or use an existing controlled reboot that successfully flushes settings). At published baseline `bce0a6a`, the actual storage interval is 600 s in `MeshCoreStorageConfig.h`; 5.3 preserves this policy. Once v4 is written, older firmware with only a v3 reader will not load it; keep an SD backup if downgrading. Identity, contact and channel formats are unchanged. Coordinates and temporary UI requests remain volatile.

Use normal production logs: `GPSService: Configuration applied: enabled=1 interval=300 s`, `Acquisition started (periodic)`, `Valid position acquired; satellites=...` when there is a fix, and the driver's last-release log if no other consumer remains. Periodic no-fix timeout at 120 s is expected in poor reception; continuous mode is useful outdoors for a first fix. No test overlay is necessary. A successful ordinary startup does not demonstrate reception, persistence or physical power-off. Focused 5.3 host checks passed 138 assertions using the actual settings codec/validation, CLI, command handler and length gate, Services coordinator, GPSService and EventBus, with simulated hardware/SDK, owner/transport boundaries and SD lifecycle. Real host files in an isolated directory exercised legacy loads, exact v4 bytes, malformed-file rejection and reload. Ordinary 5.3 target build and startup confirmed by user log (ELF `cea77a360`, runtime ready 2.289 s); physical acquisition, phone controls and v4 write/reload remain unverified. See [production baseline](MeshCoreProductionBaseline.md).

## MeshCore position selection (5.4)

`CompanionPlatformBridge.cpp` reads only the synchronized `GPSService::get_status()` value copy for position selection. It no longer reads the hardware GPS driver directly. The position callback now accepts the current owner `const NodeSettings &` (internal platform-binding signature change, not a companion protocol or ordinary application API change). It returns a `CompanionPosition` value. No receiver request/release, owner callback, wait for a fix, event dependence, SD access or new RF work. The snapshot is the last Main publication with age recalculated at selection time, not an instantaneous hardware measurement. Only a live or eligible cached observation can be selected. Negative/invalid age and coordinates outside geographical bounds are rejected; e7 coordinates convert to e6 by integer division toward zero; altitude remains mm and is valid only when explicitly flagged. Invalid positions return an empty value.

The saved enable/interval pair and applied GPSService configuration must match. During asynchronous propagation of a new policy, omit GPS location until they agree, rather than allowing a sample under an outdated, possibly longer cache lifetime. Temporary UI overrides still affect the service's effective mode; while continuous, only live observations qualify. Turning configured GPS off alone does not revoke sharing or erase an eligible cache. An independently acquired TimeService position may also be eligible. Disable sharing to prevent location transmission. No cached coordinates survive reboot.

| Current settings / observation | Explicit self-advert or signed self-advert export | Location telemetry |
|---|---|---|
| Sharing disabled | Omit coordinates | Omit GPS record |
| Sharing enabled, manual source, valid manual coordinates | Manual coordinates | Omit GPS record (no valid altitude field) |
| Sharing enabled, GPS source, eligible live/cached 3D position | GNSS coordinates | Existing LPP GPS record if authorized |
| Sharing enabled, GPS source, eligible 2D position without altitude | GNSS coordinates | Omit GPS record (altitude required) |
| GPS source, missing callback, stale/unavailable position or config mismatch | Omit coordinates, never manual fallback | Omit GPS record |

The authenticated local APP_START self-information reply retains the ability to read configured manual coordinates even with sharing disabled, but only when manual source is selected. GPS-source self-information requires sharing and an eligible GPS position; absent GPS returns the existing zero coordinate fields. Peer-signed advertisement export retains its original packet semantics. Local telemetry uses the existing sharing gate; remote telemetry retains the native known-peer, base and location permission masks. Battery and valid MCU temperature remain independent of position availability. No new altitude or sentinel is invented to satisfy the existing LPP format. Age and permission are checked at selection/packet composition, not retroactively on already queued packets. Wire format, radio queue and native signing/packet handling unchanged.

For ordinary outdoor use, configure acquisition through the smartphone or local CLI as above. Independently select the GPS source and enable sharing if location should be included. An acquisition does not send an advertisement; only a normal explicitly requested advertisement or authorized telemetry operation uses the eligible position. At a 300 s interval an observation is eligible while cached for strictly less than 600 s from its original timestamp; a failure does not refresh its age. In effective continuous mode a live fix is eligible for strictly less than 3 s. A long configured interval allows an older cached location (up to twice the interval); choose the interval accordingly.

5.4 focused host check: 156 assertions passed with C++17 strict warnings and ASan/UBSan. Actual GPSService, EventBus, Services bridge, position selector, telemetry codec and companion advanced handler compiled; actual owner-advertisement body exercised with simulated engine/owner/transport, TimeService and hardware boundaries. Covered empty/stale/expired cache, eligible cached and live positions, signed-export selection, local/remote telemetry gates and exact signed LPP encoding, manual source, no fallback, missing callback, invalid altitude, changed acquisition policy, independent TimeService acquisition and unchanged other bridge callbacks. No target checker delivered. No physical RF signing/receipt, actual smartphone behavior, GNSS acquisition or target compilation demonstrated by this host run. The user deferred physical testing until ordinary use outdoors.
