> **Current status (4 December 2026):** Stages 1–7 accepted for development; Stage 7 published at `ac206a8` after successful native startup and PMU readback. User declined further physical tests; outstanding checks are deferred, not passed. Stages 8.1–8.5 user-published; 8.5 wrist wake confirmed after final cleanup (`d7adbf3`). 8.6 native startup/ordinary functionality accepted and user-published at `4344224`; 8.7 final documentation, internal regression and cleanup user-published at `fc186d4` (native cleanup build not separately confirmed); EEZ automatic source discovery published at `1a67948`; 8.8 application corrected after initial native compile failure, host-tested, native recompile pending; Stage 9 planned. See [WATCH_UI_STAGE8.md](WATCH_UI_STAGE8.md). See [Validation](history/Validation.md) and [current documentation](README.md). The remaining milestone narratives preserve historical implementation scope and test plans, not mandatory new tests.

# Development roadmap

Current: Stage 5 ordinary startups confirmed and user-published at `838a2d3`; 4.7.4 deferred and 4.8 skipped. Stage 6 EEZ preparation baseline `08286ec`; 6.1 CO5300 driver startup and warning cleanup confirmed, user-published at `8381773`; 6.2 native CST9217/CST9220 initialized on target, user-published at `105dd8b`; 6.3 button foundation and 6.4 motion driver published by user; 6.4 native build/startup and motion firmware boot confirmed on 3 December 2026. Stage 6.5 native build/startup confirmed and user-published at `208ec611`; combined 6.6/6.7 target build and visual verification confirmed, user-published `5a81bc4`. Stage 7 native startup and PMU readback accepted on 3 December 2026 and user-published at `ac206a8`; further physical checks deferred by user. Stages 8.1–8.5 user-published; 8.5 wrist wake confirmed after final cleanup (`d7adbf3`). 8.6 native startup/ordinary functionality accepted and user-published at `4344224`; 8.7 final documentation, internal regression and cleanup user-published at `fc186d4` (native cleanup build not separately confirmed); EEZ automatic source discovery published at `1a67948`; 8.8 application corrected after initial native compile failure, host-tested, native recompile pending; Stage 9 planned. See [WATCH_UI_STAGE8.md](WATCH_UI_STAGE8.md). User deferred physical GPS checks because reception is unavailable at the PC. See [baseline](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/MeshCoreProductionBaseline.md) for recorded evidence and remaining physical checks.

| Stage | Scope and status |
|---|---|
| 1–2 | Repository, layered architecture, startup, EventBus, Scheduler — implemented |
| 3 | System/power, NVS, Board, AXP2101, XL9555, SX1262, SD, RTC, Bluetooth, GPS driver and TimeService foundations — implemented; remaining physical checks deferred |
| 4.1 | Native pinned MeshCore port — implemented |
| 4.2 | Owner task and public baseline — implemented |
| 4.3 | SX1262 adapter — implemented |
| 4.4 | Identity and persistent storage — implemented |
| 4.5 | Native BLE companion configuration — implemented |
| 4.6 | Full MeshCore protocol engine and messaging — published by user |
| 4.7 | Small extensible public application API — accepted and user-published |
| 4.8 | Headless application regression — skipped by user; unresolved scenarios handled when needed |
| 5 | GPS application integration — implemented and user-published, physical tests deferred |
| 6 | Display, touch and LVGL integration — in development |
| 7 | System power management with display and input |
| 8 | Application-controlled WatchUI framework and user application — 8.1–8.7 published; EEZ automatic source discovery published; 8.8 corrected application host-tested, native acceptance pending |
| 9 | CPU wake frequency and power optimization — planned after 8.8 |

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

### Stage 8.9 — Display performance optimization

User reports visible progressive drawing during awake navigation; disabling fade did not visibly help, increasing DMA scratch to 50 rows improved speed. Implemented two 50-row LVGL PSRAM buffers with one 50-row internal DMA scratch and owner-only async submission/drain, full-refresh coverage checks and timing diagnostics. Eight mocked host scenarios passed. User supplied native build/startup and full-transfer timings on 5 December 2026: 153–409 ms per full frame. Visual and extended physical regression pending. No new task, CPU/QSPI frequency changes or generated/application edits in 8.9. Stage 9 follows acceptance.


### Stage 8.10 — full-frame experiment and CPU-side optimization

Implemented selectable LVGL full-frame rendering (default on, partial pipeline fallback), a scoped CPU maximum lock, system DFS ceiling 240 MHz with minimum 80 MHz, paired RGB565 conversion, expanded timing diagnostics, and conservative reuse of an already-completed blank full frame during wake. No QSPI speed, application policy or generated EEZ changes. Stage 8.9 native boot confirmed; Stage 8.10 host mock checks passed, native build and physical acceptance pending. Higher global ceiling may affect other active tasks and power; see `README_STAGE8_10.md`. No release authorized.

## Stage 8.11 — display transfer optimization and log cleanup

Stage 8.10 native startup and rendering confirmed; visual progressive drawing remains. Implemented same-budget dual-slot DMA pipeline for large synchronous frames, bulk PSRAM copy followed by internal RGB565 byte swap, CO5300 SPI tag INFO suppression, and a guarded local BHI260AP sensor name patch. Target verification of performance and actual log behavior pending. Host mock regression checks passed; see `README_STAGE8_11.md`. No release authorized.

## Stage 9 — CPU wake frequency and power optimization

User-requested follow-on after Stage 8.8, now scheduled after Stage 8.9 display optimization. Measure CPU wake rate/sources, automatic light-sleep residency and active time, BHI260AP non-wake FIFO contribution (including step reports), batching and unnecessary task notifications/deadlines. Compare idle current and battery behavior under repeatable conditions. Diagnostics must be opt-in and measurement overhead controlled. Keep working wrist/touch wake, LoRa reception, BLE connectivity and existing safety behavior. Do not disable non-wake FIFO interrupts without evidence and an approved alternative. No Stage 9 implementation or power measurement yet.

## Stage 8.12 — panel-native rendering and experimental direct PSRAM DMA

Baseline: GitHub `main` at `e116c1791a4d6427e7d16091e9e5501e71d1c9e3`. Stage 8.11 physical test confirms improved display appearance: eight logged full refreshes have flush phases of 61.6–68.5 ms, versus about 74 ms in 8.10. Stage 8.12 implements LVGL RGB565_SWAPPED with an independently selectable native RGB565 fallback, copy/swap timing split, and optional aligned PSRAM DMA for full frames with a copied tail. Direct DMA is opt-in because ESP32-S3 PSRAM contention can cause DMA underflow. The first target build should use the default swapped + scratch mode, then A/B test direct DMA with the same screens and active BLE/LoRa. Keep 40 MHz QSPI, 240 MHz render boost, panel wake/blank policy and generated EEZ files unchanged. Host mock tests passed; native compilation, display colors, power, and physical timing remain pending. No release authorized. See `README_STAGE8_12.md`.

**Target result:** Stage 8.12 A (swapped RGB565 with internal scratch) compiled and ran on the watch. Six full frames took 67.98–201.67 ms; flush phase 26.37–28.99 ms, with zero byte-swap time. Stage 8.12 B failed during startup with SPI DMA TX underflow and LCD color submission errors. Direct DMA at 40 MHz is rejected for ordinary operation; leave it disabled. User published the working baseline `86c00eeb2aaaa433ca16f2e52753272c2c440294`.

## Stage 8.13 — LVGL compiler optimization

Apply private `-O2` to the managed LVGL 9.5.0 component only, after ESP-IDF project configuration. The optimization is unconditional and repository-owned; no custom command-line parameters or cache switches. Preserve global sdkconfig, assertions, the Stage 8.12 A transport, 40 MHz QSPI, CPU lock, sleep/wake, and all application/generated EEZ files. Remove the duplicated obsolete CPU frequency text from the PowerService startup log; System remains the authority for clock policy. Host CMake mock builds and compile-command checks passed; native ESP-IDF build, watch timing and physical regressions pending. No release authorized. See `README_STAGE8_13.md`.

The user explicitly deferred Main screen logo changes and is interested in SD-card storage instead. Future separate work: load a bounded, validated display-sized asset into PSRAM via the existing SD request/session/release contract, retain its descriptor/pixels while in use, and use a safe placeholder on absent/invalid media. No logo, decoder, filesystem or EEZ changes in 8.13. Next: Stage 8.14 dirty-region optimization and TE investigation; Stage 8.15 optional QSPI speed investigation. User publishes each verified stage to GitHub; that revision becomes the next baseline. Deliver only changed production files and documentation.

## Stage 8.14 — dirty-region rendering and experimental TE synchronization

User-published Stage 8.13 at `3fb8f625f31e27523639e2d65128363c85ada510`. Native build/startup passed; normal Main screen repeat 199.792 ms total / 172.666 ms before flush / 27.126 ms flush, after a single 541.558 ms startup outlier. Retain the repository-owned LVGL-only `-O2`, swapped RGB565, 40 MHz QSPI and scratch transport (direct PSRAM DMA off). Default screen-sized PARTIAL rendering preserves render-first full invalidations for page changes and wake while allowing packed full-width even-row widget updates. Preserve small-buffer fallback, complete wake coverage, blank-frame reuse, CPU lock, lifecycle and error handling. Optional GPIO6 TE synchronization uses bounded owner-side wait before a visible complete frame, disabled by default until the hardware A/B test. No GPIO wake source, new timer, generated UI or logo changes. 59 host mock scenario executions passed (13 driver default, 13 TE-enabled, 19 dirty-port, 14 legacy-port); native build, real LVGL colors/region rendering and TE optical verification pending. See `README_STAGE8_14.md`. No release authorized. Next: Stage 8.15 optional QSPI investigation; Stage 8.16 SD-card image service proposed. Only user-published source is the next development baseline.


## Stage 8.15 — experimental 80 MHz display QSPI

User-published baseline `f1f77a2dabce7257a583ef9081df8a5240c5ff09`. Stage 8.14 native dirty-region test: 126,280 bytes in 7 transfers, 25.483 ms total, 9.316 ms flush phase; seven visible full-frame TE tests received an edge each, zero timeouts, mean wait 5.377 ms and mean transfer phase excluding TE 26.453 ms. User authorized starting at 80 MHz. Set the repository-owned `qspi_clock_hz` constant in the CO5300 public header to 80,000,000 and pass it to the existing dedicated SPI3 LCD IO configuration; label the startup value as requested, not measured. Keep TE enabled as published, direct PSRAM DMA off, dirty-region rendering, internal scratch, 240 MHz boost, scoped LVGL -O2 and all lifecycle/error paths unchanged. Manual rollback to 40 MHz in source if any optical corruption or transport error occurs; no automatic retry. Native compilation, electrical and physical acceptance pending. See `README_STAGE8_15.md`. Next: SD-card image loading service (Stage 8.16), after successful user verification/publication. No GitHub writes or release.
