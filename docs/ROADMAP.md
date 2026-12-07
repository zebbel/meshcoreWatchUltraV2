> **Current status (7 December 2026):** Stage 9.6 accepted and user-published. Stage 10.1 MeshCore v1.19.0 integration accepted (11/11); Stage 10.2 message/CLI compatibility accepted (16/16 user-reported) and centralized 510-contact capacity user-published at `c1b4bbc4`. Stage 10.3 CRC protection accepted (13/13), CMake source registration corrected and user-published at `38c12def888aabb45c00b5ea5859868cccbd5c53`; specialized CRC-negative RF tests remain unverified. Stage 10.4 GPS CLI/native validity changes implemented; six basic target checks passed, nine GPS checks not run. Android local CLI confirmed working; Stage 10.4a cleanup accepted 7/7; GPS status/fix reply confirmed, eight original GPS checks remain not run. Stages 10.4/10.4a user-published `05d6191cb4f887eb42a19cd74908b5ea3b370fe3`. Stage 10.5 fractional timezone/custom BLE name implemented; native build and changed name after hardware power cycle confirmed; software reboot exposed PMU startup failure. Stage 10.5a accepted 14/14 (ten software reboots), fractional offset/custom name persistence and ordinary regressions passed; Stages 10.5/10.5a user-published `cdc94b7ea36cf912fd233575826effe8de75702e`. Stage 10.6 existing binary request/telemetry push compatibility verified by host tests; no production change, physical interoperability pending. Stage 10.6 documentation user-published at `78129ddf770861697f8d8234c309270e7ace37af`; the published tree does not contain its three host-test files, which are re-delivered here. Stage 10.7 host regression and documentation complete; final target acceptance pending. Five current host suites passed 191,702 assertions, and 13 mocked CMake registration checks passed. No production firmware changes or release authorized. See [Stage 10 handover](../MESHCORE_V1_19_UPDATE_HANDOVER.md). No new release authorized; no electrical savings measured.

# Development roadmap

| Stage | Scope and status |
|---|---|
| 1–3 | Layered architecture, Startup, EventBus, Scheduler, hardware foundations — implemented |
| 4.1–4.7 | Native MeshCore engine, storage, companion and public application API — published |
| 4.8 | Headless application regression — skipped by user |
| 5 | GPS application integration — published; outdoor/physical tests deferred |
| 6–7 | Display, touch, LVGL and coordinated power — published |
| 8.1–8.7 | WatchUI framework, application boundary and framework cleanup — published |
| 8.8 | Reference application and user refinements — published |
| 8.9–8.15 | Display optimization, dirty regions, TE and 80 MHz QSPI — published |
| 8.16 | Remove obsolete display experiments and temporary READMEs; consolidate docs — user-published |
| 9.1 | Battery-session power and wake diagnostics — native measurement passed, published |
| 9.2 | PMU IRQ / sleep guard / reconnect and sleep opportunity diagnostics — revision 7 hardware functional acceptance complete; published |
| 9.2b | Slow charging investigation — skipped by user; charging now works normally |
| 9.3 | Optimize unnecessary wake-ups — 9.3.1 BLE interval optimization passed and published; 9.3.2 disconnected advertising skipped by user |
| 9.4 | Optimize CPU active time — SDK PM/idle IRAM fast path; native measurement, functional acceptance and publication complete |
| 9.6 | Cleanup, documentation and regression — user-confirmed target acceptance and publication |
| 10.1 | MeshCore v1.19.0 integration and peer mapping — target accepted; user-published `4efa380c` |
| 10.2 | UTF-8/padding, ACK and CLI compatibility — target accepted; user-published `c1b4bbc4` |
| 10.2a | Centralized 510-contact capacity — user-published `c1b4bbc4`; full-capacity test not separately verified |
| 10.3 | Native SX1262 CRC-presence verification — accepted 13/13; corrected source registration; user-published `38c12def`; negative RF cases unverified |
| 10.4 | Local GPS CLI, native validity checks and optional guard evaluation — basic target regression passed, status/fix CLI confirmed; eight original GPS checks not run; user-published `05d6191c` |
| 10.4a | Android CLI compatibility and removal of temporary diagnostics — cleanup accepted 7/7, user-published `05d6191c` |
| 10.5 | Fractional timezone and custom BLE name — accepted with 10.5a checks, user-published `cdc94b7e`; detailed edge cases still to verify |
| 10.5a | Bounded PMU startup recovery — 14/14 target checks passed, user-published `cdc94b7e` |
| 10.6 | Optional telemetry subscriptions — existing command 50 / 0x8C path host-verified; documentation user-published `78129dd`; host test files re-delivered in 10.7; physical client/repeater acceptance pending |
| 10.7 | Final selected-scope regression and documentation — 191,702 fresh host assertions and 13 registration checks passed; target acceptance pending |

See [current documentation](README.md), [WatchUI specification](WATCH_UI_STAGE8.md), [display performance history](history/DisplayPerformance.md) and [validation](history/Validation.md). The following earlier milestone narratives retain historical decisions and evidence.

## Completed 4.6 work

4.6.1 passive native engine; 4.6.2 advertisements/discovery; 4.6.3 direct/channel messaging; 4.6.4 indexed volatile inbox; 4.6.5 smartphone synchronization; 4.6.6 advanced requests, scopes, data plane, CLI, local services, lifecycle and protocol audit; 4.6.7a architecture audit; 4.6.7b component restructuring; 4.6.7c permanent protocol v14; 4.6.7d integrated regression; 4.6.7e consolidated baseline and ordinary startup. The practical development gate reported 307 passed, zero failed; smartphone display of three messages confirmed. Ordinary pre-cleanup production boot succeeded. Final complete removal of first-party development-only source is a cleanup, not a feature or a release. Rebuild and confirm ordinary startup before proceeding.

## 4.7 — Public application API

Agreed scope: status, received-message history, delivery state and sending predefined texts to private contacts and channels. The UI owns templates and selection/confirmation. The smartphone continues to administer settings, contacts, channels and advanced functions. Preserve existing configuration APIs and companion behavior without expanding the watch-facing configuration surface. No new permanent tasks or persistent formats, no duplicate authoritative dataset. Future typed functions can reuse the same owner without exposing a BLE wire dispatcher.

| Increment | Scope | Status |
|---|---|---|
| 4.7.1 | Combined application status; reuse bounded contact/inbox access; opaque read-only channel recipients | Accepted: 10/10 target checks |
| 4.7.2 | Bounded asynchronous command IDs and correlated results | Accepted: 10/10 target checks, 40/40 commands |
| 4.7.3 | Local private/channel text submission and message delivery status; independent of Bluetooth | Accepted: 8/8 automatic, 2/2 RF (phone connected; channel remote receipt not proven) |
| 4.7.4 | Smartphone history of watch-originated messages | Deferred by user; no compatible v14 outgoing-history frame |
| 4.7.5 | Compact event hints and final public contract | Accepted: 10/10; real incoming channel record, matching identity and both BLE states |
| 4.7 cleanup | Remove sole temporary checker, consolidate docs | User-published at `bce0a6a`; ordinary startup not separately observed |

The single incremental WatchUI consumer has been removed in the published 4.7 tree. No old checker, external harness or new verification build mode is retained. See [MeshCoreApplicationAPI](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/MeshCoreApplicationAPI.md). Protocol v14's receive-message response frames have no documented outgoing-history direction field; do not encode outgoing private messages as incoming messages from their recipients. No outgoing history extension is included in 4.7. Revisit only when a compatible mechanism or app support is agreed. Existing incoming synchronization is unchanged.

## Stage 5 — GPS application integration

Agreed: disabled/periodic/continuous acquisition; phone controls persistent enable/interval; eligible cached positions may be shared; acquisition and sharing are independent; no automatic advertisements. GPSService and TimeService have independent named ownership of the existing MIA-M10Q worker. See [GPSService](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/GPSService.md).

| Increment | Scope | Status |
|---|---|---|
| 5.1 | Main-owned GPSService, mode scheduling, periodic timeout, driver fault/release handling | Ordinary startup confirmed; physical acquisition not yet exercised |
| 5.2 | Public position cache, age/validity, acquisition requests and event hints | Ordinary startup confirmed; physical acquisition not yet exercised |
| 5.3 | Smartphone GPS custom variables, authenticated local CLI and compatible persistence | Ordinary startup confirmed; physical controls and persistence unverified |
| 5.4 | Eligible position selection for existing advertisements and telemetry | Ordinary startup confirmed; user-published at `838a2d3` |

No new permanent task, automatic RF or position broadcast. Practical functional checks only; production WatchUI remains unchanged. Cache validity, sharing and configuration instructions are defined in [GPSService](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/GPSService.md). Settings v4 reads prior v1–v3 files. Stage 5 accepted for development and published. User deferred physical GPS, acquisition timing, phone settings, persistence and RF position sharing until normal outdoor use. No temporary checker or additional test milestone required.

## Stage 6 — Display, touch and LVGL integration

User owns EEZ design, exports and application logic. LVGL 9.5.0 exactly for both designer and firmware; Flow disabled. Default inactivity 10 s, brightness 40%, both buttons, touch and wrist wake enabled. When VBUS is present, wake display and keep it awake even after battery charging finishes; on disconnect resume the 10 s inactivity timeout. Use the existing cached PMU state/events, no extra polling. Prefer PSRAM for eligible LVGL allocations, rendering buffers and application data (and task stack only where SDK/cache-safety restrictions permit); immutable fonts/images/firmware in flash, ISR/critical/DMA buffers in required internal memory. Display controller and LVGL suspend independently of MeshCore, no automatic display wake on network activity. Ask the user before unapproved implementation decisions.

| Increment | Scope | Status |
|---|---|---|
| 6.0 | EEZ configuration and generated source | User-published `08286ec` |
| 6.1 | [CO5300](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/CO5300.md) driver; ordinary controller sleep, retain ALDO2; official Espressif 2.2.0 | Ordinary startup confirmed; warning cleanup confirmed; user-published `8381773` |
| 6.2 | [CST9217/CST9220](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/CST9217.md) native driver; normal scanning for active/wake-only, reset-required sleep if touch wake disabled | Target startup confirmed; user-published `105dd8b`; physical touch/wake not fully verified |
| 6.3 | [Buttons](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/Buttons.md): GPIO0 debounce and level wake; PMU POWER edges/long/short; events only | Ordinary target startup confirmed; user-published `b84ae8b`; physical press/wake checks deferred |
| 6.4 | [BHI260AP](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/BHI260AP.md): pinned Bosch API/Klio, wrist, steps, activity, stationary/significant motion, orientation and independent one-shot IMU | User-published; native build/startup, firmware boot and default IDs 67/52 enabled; physical motion tests deferred by user |
| 6.5 | [LVGL 9.5.0 port and display buffers](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/LvglPort.md) | Native build/startup confirmed; user-published `208ec611` |
| 6.6 + 6.7 | [WatchUI owner, sleep/wake, scheduling and EEZ integration](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/WatchUI.md) | Native build/startup and visible EEZ Main screen confirmed; user-published `5a81bc4` |

Stage 7 addresses overall power consumption using complete display/touch/motion infrastructure. Stage 8 is the user application. No automatic GitHub publication or release.

## Stage 7 — System power management

Short POWER press wakes the display. A POWER hold of 2 seconds notifies the UI to show the user-owned shutdown confirmation screen; no unconfirmed software shutdown. On confirmation, expose a public shutdown request API, reuse the existing MeshCore lifecycle, freeze new operations, save dirty MeshCore state, stop LoRa/Bluetooth/GPS, suspend LVGL and sleep the display, disable unused peripherals and request AXP2101 power-off. Recover if the request fails. Verify persistence, shutdown and subsequent power-on. Configure and verify the PMU independent 10-second emergency cutoff; it must work even when ESP32 firmware is frozen. Pressing POWER when off powers on the watch. Emergency cutoff cannot guarantee graceful persistence. Normal display sleep remains independent of shutdown. These are the agreed requirements. The new infrastructure does not implement a user-owned confirmation screen.

## Deferred work

4.8 was explicitly skipped; Stage 4 is closed for development. Unverified scenarios remain unverified: concurrent workloads, local sends with Bluetooth fully disabled, target EventBus saturation with the current API, remote interoperability, physical storage recovery and prolonged stability. Investigate actual defects when observed rather than requiring another dedicated regression stage. Destructive identity/reset/bond deletion and hardware shutdown need separate authorization and suitable data backups. GPS acquisition remains deferred; Stage 6 introduces display/touch/motion/LVGL and their wake/sleep foundations; Stage 7 addresses system sleep/wake, USB reconnect, battery and power optimization; Stage 8 the real watch application. Earlier isolated or mocked checks are not proof of these physical cases. No repeat of removed isolated suites is a prerequisite unless a defect requires targeted external investigation.

Stage 6.4 deferred checks: physical wrist and step events, interrupt processing, automatic light-sleep wake, current draw and long-term stability. Stage 6.5 was accepted with the panel asleep. Combined 6.6/6.7 target acceptance requires ordinary build/startup, actual EEZ screen output and MeshCore ready; extended touch/button/wrist/light-sleep/current tests may be deferred by user. Stage 7 remains separate.


### Stage 6 acceptance and Stage 7 delivery

On 3 December 2026 the user built/flashed combined 6.6/6.7 (ELF `09565f0e5`), confirmed the EEZ Main screen visible, and published `5a81bc4`. Startup barrier 2.212 s, display awake 2.852 s at 40%, MeshCore ready 3.302 s (LoRa/BLE/SD, 157 contacts, two channels), BHI ready 7.782 s with virtual IDs 67 and 52. After BLE: internal free 199107 B, largest 126976 B; PSRAM free 7676328 B. Stage 6 accepted for development; physical input/wake, VBUS hold, GNSS, current and extended stability checks deferred.

| Increment | Scope | Status |
|---|---|---|
| 7.1 | Main-owned PowerService and owner mailbox | Native build/startup passed; published |
| 7.2 | AXP2101 2 s IRQ / 10 s cutoff and UI confirmation hint | Native readback passed; physical threshold and prompt deferred |
| 7.3 | Freeze admission, 30 s drain, persist, release radio/BLE/GPS/display/motion and failure recovery | Native build/startup passed; real shutdown and recovery deferred |
| 7.4 | Retain VBUS guard, conservative input limiting classification, fresh battery/rail shutdown interlock, transition diagnostics | Implemented; physical USB reconnect deferred |
| 7.5 | Existing 80–160 MHz automatic light sleep; on-demand battery/heap/PM lock diagnostics, measurement plan | Infrastructure only; no physical power measurement or optimization claim |
| 7.6 | Native build/startup, safe physical shutdown, recovery, power-on and current measurements | Native startup passed; physical checks deferred by user |

See [PowerService](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/PowerService.md). No release authorized.

## Stage 8 — WatchUI framework redesign

The user approved the seven-increment redesign and published its [living specification](WATCH_UI_STAGE8.md). Stage 7 display sleep was confirmed working after `5d0255e`. Stage 8.1 moved normal startup, inactivity, USB and wake decisions into user-owned `watch_ui/application/`, with explicit deferred display API and requested/applied status. The user supplied native build/startup evidence and published `fc94648`; the pre-existing wrist-wake issue was resolved in 8.5. Stage 8.2 implements the approved 64-event hybrid bridge, 16-callback budget, nine coalesced status slots, subscriptions, global handler, sanitized BLE notification, overflow and shutdown coordination. Host regression and native startup passed; user-published at `c972ea3`. Stage 8.3 implements the approved shared 32-slot pool, owner-scoped IDs, three eligibility modes and work-triggered EEZ refresh. The compulsory 100 ms tick and policy deadline are removed; the user-published 5 s timeout is now a one-shot application timer. Native startup passed and the user published Stage 8.3 at `4adefb4`. Stage 8.4 implements approved N-B/S-B: unified EEZ/C++ deferred navigation, logical versus visible state, static screen classes, shared screen-owned timers and routed event subscriptions. Native startup and later display wake passed; user-published `c0c1ae1`. Stage 8.5 implements I-B/W-B/T-B, per-contact capture, configurable gestures and BOOT timing, independent sources, held-wake forwarding, and opt-in wrist diagnostics; host checks and native startup passed. Identity remap corrected direction; the bounded post-enable FIFO service failed to restore reliable wake. User reported success after enabling both FIFO interrupts. Approved cleanup removes the startup workaround; native startup and battery wake confirmed by the user, published `d7adbf3`. Step counting/other axes and current remain unmeasured. Stage 8.6 completes initial application migration: optional public activity and applied-state observers replace transitional policy hooks, settings declarations live in user application, no mandatory tick or persistent schema; existing screen classes and all defaults retained. Host integration and native startup passed; the user confirmed ordinary functionality and published `4344224`. Stage 8.7 closes framework documentation, regression and safe cleanup; see [regression record](watch_ui/Regression.md). Stage 8.8 implements the approved reference application; see [flow](watch_ui/ApplicationFlow.md). The first native build failed; corrected application host checks passed, and the user subsequently published the application with settings and charging brightness refinements at `5299a48`. Detailed physical checklist is not separately confirmed. Consult the living specification for exact gates and progress.

## Stage 8.9–8.15 — display performance (published)

The published production configuration is LVGL 9.5.0 RGB565_SWAPPED, screen-sized PARTIAL rendering with low-memory fallback, internal dual-slot DMA, 80 MHz requested QSPI, visible full-frame TE synchronization, scoped 240 MHz rendering lock and LVGL-only `-O2`. User supplied native build/startup, dirty-region and TE results, and uploaded Stage 8.15. Direct PSRAM DMA was rejected after TX underflow. Long-term optical stability, actual electrical clock and power remain unmeasured. Historical measurements and decisions are consolidated in [DisplayPerformance](history/DisplayPerformance.md); current implementation contracts are in [CO5300](hardware/CO5300.md) and [LvglPort](watch_ui/LvglPort.md).

## Stage 8.16 — cleanup and documentation closeout

Baseline `8e51b1ba030e5ccf293d4f4237e98439d7081b72`. Remove failed direct-PSRAM DMA and its alignment/tail/byte-count experiment, legacy rendering/serial A/B switches, stage-specific log text and redundant refresh INFO output by default. Keep native-order public draw APIs, full/dirty rendering, automatic low-memory fallback, safe final DMA drain, TE timeout/setup recovery, 40 MHz source rollback, LVGL-only optimization, CPU lock and driver counters. Retain the user-owned Main logo and EEZ source unchanged. Remove the eight stage-specific root READMEs after extracting the overlay; previous versions remain in Git history. No test harnesses or scripts included. No persistent data or version changes. Host regression passed; user publication confirmed at `9b4ebf5`. Separate native cleanup results and visual checks were not supplied. See [cleanup history and deletion instructions](history/DisplayPerformance.md#stage-816--cleanup).

SD-card image loading is not a scheduled milestone. Implement only if a real application requirement is agreed; the Main logo is test content. No SD or image service implementation in this cleanup.

## Stage 9 — CPU wake frequency and power optimization

The accepted production policy is 100 Hz / two idle ticks (20 ms), 80–240 MHz DFS, SDK sleep/idle IRAM fast path, guarded automatic light sleep, corroborated VBUS/cold-battery evidence and fresh shutdown interlocks, and a 60–90 ms eligible BLE connection interval request. EEZ remains the sole owner of screen design. Both BHI260AP FIFO IRQs remain enabled. Preserve LoRa, BLE, storage, wrist/touch/button wake, charging and shutdown. Detailed diagnostic methods, historical experiments and measurements are retained in [PowerDiagnostics](hardware/PowerDiagnostics.md); the [published historical roadmap](https://github.com/zebbel/meshcoreWatchUltraV2/blob/7b04bd3d3abc08f94733c8e0b9f21c3270fa7e17/docs/ROADMAP.md#stage-9--cpu-wake-frequency-and-power-optimization) preserves the complete revision narrative. These old experiment instructions do not apply to the production build.

### 9.1 and 9.2 — measurement and sleep safety (accepted)

Initial native measurements showed the application USB guard remained held and light sleep was prevented. Corrected PMU IRQ bank, retained acknowledged removal/insertion evidence, USB host-edge refresh and bounded settle probes restored reliable guard release. The 30 ms threshold prevented sleep opportunities; the accepted 20 ms threshold enabled automatic light sleep. Revision 7 fixed battery-only cold-start graceful shutdown even with the empirically unavailable VBUS ADC code, preserving fresh PMU/IRQ/host/rail checks. The user verified graceful shutdown, charging protection, standalone wall charger, BLE/LoRa and wrist/touch/buttons. Cold boot produced 1465 successful calls, zero rejections and 58.60% known-call time including startup. Charging investigation (9.2b) skipped by user because charging works normally.

### 9.3.1 — BLE interval (accepted)

Native 30 ms versus 90 ms interval comparison; accepted request 60–90 ms only once per eligible ready connection, preserving latency and supervision timeout. 64.3% lower successful sleep wake frequency and 13.27 percentage points higher known sleep-call time in the tested window. User passed messaging, contact list, reconnect and wake interactions; published `37c869504328f7aa0e69905de444dfe645692fa7`. 9.3.2 disconnected advertising skipped by user. No change to advertising.

### 9.4 — SDK PM fast path (accepted)

Stage 9.4 native ELF `c89f7c11e`, `37c8695-dirty`, ESP-IDF 6.1.1, compiled 6 December 2026 15:51:45: 87.277298 s battery window, 72.600094 s known-call time, 967 successful and zero rejected sleeps, 954 timer/13 GPIO wakes, longest call 79.189 ms, 2286 skipped evaluations, zero ambiguous calls, BLE 90 ms/latency 0/supervision 5000 ms stable and zero disconnects; no PMU IRQ service failures. Stage 9.4 reduced post-BLE free internal heap from 194367 to 185887 bytes (8480 bytes = 8.28 KiB), largest block 118784 to 110592 bytes. Native build, messaging, BLE reconnect, wrist/touch/button wake, graceful shutdown, USB charging detection and shutdown protection all user-confirmed. User uploaded this accepted baseline at `7b04bd3d3abc08f94733c8e0b9f21c3270fa7e17`. The shorter active-time proxy is encouraging but session length, RF traffic and settling differ. No exact CPU utilization or electrical savings established. The user skipped charging investigation, disconnected advertising optimization and independent consumption/runtime measurement.

| Native stationary run | Window (s) | BLE interval | Known sleep calls | Calls/s | Known sleep-call time | Skipped evaluations/s |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 9.1 initial | 60.06 | Not measured | 0 | 0 | 0% | Not measured |
| 9.2 revision 5, 20 ms | 163.83 | Not measured | 4965 | 30.31 | 67.45% | 1403.6 |
| 9.3.1 reference | 46.56 | 30 ms | 1423 | 30.56 | 68.19% | 1063.8 |
| 9.3.1 accepted | 64.43 | 90 ms | 702 | 10.90 | 81.46% | 79.82 |
| 9.4 accepted | 87.28 | 90 ms | 967 | 11.08 | 83.18% | 26.19 |

All fractions include SDK sleep-call entry/exit overhead and cannot establish exact hardware residency or current consumption. Independent electrical and full-discharge tests are not required by the user.

### 9.6 — cleanup and documentation

Baseline `7b04bd3d3abc08f94733c8e0b9f21c3270fa7e17`. Remove the `PowerDiagnostics` component and its three hidden measurement/profiling/threshold Kconfig symbols, PMU measurement counters and ring/history API, Scheduler measurement counters, motion FIFO measurement counters, BLE timing collector/API and the A/B boolean. The Scheduler and BHI260AP source and public header bytes match the pre-instrumentation Stage 8.16 Git blobs exactly. Keep ordinary faults/transition logs and the original PowerService snapshots and on-demand lock dump API (without profiling). Normal BOOT still reaches the Buttons and application owners; no report/replay callback remains. BLE retains the internal once-per-connection eligible 60–90 ms request, valid descriptor, authenticated/subscribed checks, unchanged latency and timeout, and no retry on rejection. No advertising or controller clock change. Keep 100 Hz/2 ticks, 80–240 MHz DFS, IRAM fast path, native USB protection and all revision 7 PMU/shutdown logic; no generated EEZ changes. Stage 9.6 implementation and host verification complete; native cleanup build and functional acceptance pending. No new release or GitHub publication by the assistant.

Install over the published Stage 9.4 checkout following [Stage 9.6 migration](DEVELOPMENT.md#stage-96-migration-from-stage-94). ZIP cannot delete files. Disable all three saved SDK profiling/callback options, leaving other settings intact. The build rejects retained profiling or changed accepted timing/IRAM options. Historical measurement procedures remain in PowerDiagnostics.md only. No replacement collector or test task is introduced.

Host verification (Stage 9.6): actual cleaned PMU/System/hardware code passed 705 assertions in six mocked hardware scenarios; the published baseline with collector disabled passed 703 assertions. All 368 operational trace rows matched (including I2C operations, wake requests, IRQ retry/rearm, deadlines, key sequences, VBUS lock and cutoff authorization). Cleaned Bluetooth GAP code passed 111 checks and the connection-interval policy passed 256,176 assertions. The unchanged PMU policy passed 105,521 assertions; the Scheduler passed 20 checks, PowerService 39 and EEZ application controllers 108. Strict C++17 warnings-as-errors and undefined-behavior sanitizer were used. Production configuration compiled against host stubs; eight incompatible profiling/timing/IRAM configurations were rejected. The Scheduler and BHI260AP source/header pairs match the previously published pre-instrumentation blobs. These checks do not replace a native ESP-IDF build or real sensor/radio/power verification; the target toolchain is unavailable in this environment. No electrical savings claimed.
