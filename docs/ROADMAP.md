# Development roadmap

**Current milestone:** 3.6 — SX1262 (1 MHz RX stability verified; production cleanup regression pending).
**Baseline:** New ESP-IDF project exists in `zebbel/meshcoreWatchUltraV2`, branch `main`. Foundation source verified in GitHub; user confirmed successful target build and watch execution. User supplied a successful ESP-IDF v6.1.1 boot log for V2 with EventBus initialization (64 events, 32 subscriptions) and all five layers. Runtime POWER-key event delivery verified on target; broader concurrency tests pending.

## First major goal — headless MeshCore

The user prioritizes operational MeshCore before watch-specific hardware. Complete the radio, storage, time and companion transport dependencies, then integrate MeshCore. The full five-layer architecture remains unchanged. Stage 4 starts as soon as these dependencies are ready; it does not wait for all of Stage 3.

| Order | Milestone | Component | Status |
|---|---|---|---|
| 1–5 | 3.1–3.5 | System, NVS, Board, AXP2101, XL9555 | Initial target verification passed; deferred integration checks below |
| 6 | 3.6 | SX1262 | 1 MHz RX verified; cleaned build regression pending |
| 7 | 3.7 | SD | Pending |
| 8 | 3.8 | PCF85063A | Pending |
| 9 | 3.9 | Bluetooth | Pending |
| 10 | 4 | MeshCore | Pending |

Headless exit criteria: send and receive MeshCore messages over LoRa, connect and communicate with the smartphone companion app over BLE, and retain identity, contacts and settings across restarts. Verify radio/storage coexistence, RTC/time integration and relevant regression behavior. Preserve automatic sleep configuration; actual disconnected sleep/wake remains a functional integration check. Pairing procedure, storage layout, radio API and task handoff are not yet agreed. No display, touchscreen, Buttons, GPS, motion, haptics, NFC or audio implementation is required before this goal. Resume those deferred components after headless MeshCore is operational; agree their exact order later.

Work on one milestone at a time. Agree requirements before implementing that milestone. Keep every completed milestone buildable and test on hardware where appropriate. Update this file with actual results, not expected outcomes.

| Stage | Status | Scope | Exit criteria |
|---|---|---|---|
| 1. Foundation | Completed | Minimal project skeleton, layer coordinators, build configuration, docs | Clean ESP32-S3 build; flash/serial confirms all layer init paths; no legacy dependencies |
| 2. Core | In progress | Typed EventBus, bounded queues, startup barrier, dispatch and idle behavior | Fan-out, ordering, overflow, cross-task publication and startup tests; no busy-spin |
| 3. Hardware | In progress | Integrate MeshCore prerequisites first; defer remaining watch hardware until after Stage 4 | Per-peripheral smoke tests; safe power/bus ownership; optional failure isolation |
| 4. MeshCore | Pending | Dedicated unpinned task, protocol, LoRa, storage, BLE companion | Radio RX/TX, companion communication, persistence and headless operation verified |
| 5. Background services | Pending | GPS task, time, position sync, notifications | GPS acquisition/retry and RTC/time/position behavior verified; task ownership tests |
| 6. Power integration | Pending | Refine application power policies, guards and wake sources | Functional sleep/wake and GPS, BLE and radio regression verification; no current measurements |
| 7. UI foundation | Pending | Dedicated UI task, LVGL rendering, generated EEZ screens, touch integration | Display initialization, input, full refresh and safe pause/resume verified; no Flow |
| 8. Watch UI | Pending | Navigation, clock, battery, GPS/BLE indicators, charging, pairing, settings and inactivity | Screen behavior and wake/pairing scenarios verified; full regression pass |

## Milestone 1 checklist

- [x] New repository and initial ESP-IDF project created by user; repository tree verified.
- [x] Foundation architecture agreed in discussion.
- [x] Add these four documents to `docs/` in the new repository.
- [x] Establish root CMake component discovery for the five layers.
- [x] Replace generated empty C entry point with minimal C++ `main.cpp` in the new project.
- [x] Create only the layer coordinator components and their public `init()`/`loop()` APIs.
- [x] Provide safe minimal runtime idle behavior; no unbounded spinning.
- [x] Set necessary ESP32-S3 baseline configuration; avoid premature hardware/library dependencies.
- [x] Build with ESP-IDF v6.1.1.
- [x] Flash and verify serial startup if authorized by user on local hardware.
- [x] Record build and test results; review before progressing.

The EventBus and startup barrier are milestone 2, not required as fully functional implementations in milestone 1. Empty directory placeholders are optional; Git tracks files, not empty directories. Do not copy the existing firmware wholesale.

## Milestone 2 checklist

- [x] Step 2.1: typed EventBus source and integration prepared.
- [x] Step 2.1: build and startup on ESP32-S3 verified by user boot log.
- [x] Remove BatteryChanged from definition and variant (user change verified in GitHub). Evaluate remaining events when consumers are implemented.
- [x] Step 2.2: startup barrier source and Core integration prepared.
- [x] Step 2.2: target build and startup release verified in user boot log; worker wait/release remains pending.
- [x] Step 2.3: event-driven Main-task waiting source prepared.
- [x] Step 2.3: target build and startup reached; periodic deadlines and PMU IRQ event delivery verified; cross-task wake and worker handoff remain pending.
- [ ] Step 2.4: target concurrency, overflow and startup regression tests.

## Hardware milestone 3.1 — System

- [x] Dynamic Scheduler uploaded to GitHub (`f9b1735`).
- [x] System source prepared: DFS 80–160 MHz and automatic light sleep, USB host protection.
- [x] Required options enabled; user boot log confirms successful power management configuration and startup. GitHub baseline `771ccfd` includes sleep log suppression; cleaned output verified by subsequent boot log.
- [ ] Verify natural wake behavior as peripherals are introduced.

No artificial wake or power measurement requirements.

## Hardware milestone 3.2 — NVS

- [x] NVS adapter source and hardware integration prepared.
- [x] Target build and NVS initialization verified.
- [x] Custom no-OTA partition table and 8 MiB PSRAM memory test verified.
- [ ] Persistent reads/writes verified when real settings consumers are implemented.

## Hardware milestone 3.3 — Board

- [x] Shared bus and pin infrastructure source prepared.
- [x] Target build and Board initialization verified.
- [x] Actual I2C transactions verified with AXP2101.
- [ ] SPI transactions and disconnected sleep behavior pending.

Board startup and I2C communication verified during AXP2101 integration.

## Test record

| Date | Milestone | Test | Result |
|---|---|---|---|
| 2026-11-28 | 1 | ESP-IDF build and run on watch | Passed, user confirmed |
| 2026-11-28 | 2.1 | Host C++17 EventBus tests using FreeRTOS lock/task stubs | Previously reported passed; host test files are no longer part of source delivery |
| 2026-11-28 | 2.1 | Target build, flash and serial startup | Passed; runtime dispatch not demonstrated |

| 2026-11-28 | 2.2 | Startup target build and boot | Passed; release logged; worker synchronization pending |
| 2026-11-28 | 2.3 | Dynamic-deadline Scheduler and PMU IRQ | Periodic deadlines and POWER event delivery passed; cross-task wake pending |
| 2026-11-28 | 3.1 | System target build and connected boot | Passed; actual light sleep/wake pending |
| 2026-11-28 | 3.2 | NVS target build and boot | Passed; persistent read/write pending |
| 2026-11-28 | 3.2 | Custom partitions and PSRAM | Boot verified; 8 MiB memory test passed |
| 2026-11-28 | 3.3 | Board target build and boot | Passed |
| 2026-11-28 | 3.4 | PMU initialization, battery, rail readback, deadlines, POWER event | Passed; charger transitions, rail switching and sleep pending |
| 2026-11-28 | 3.5 | XL9555 target build, startup, SD presence/removal | Passed; reinsertion, runtime output switching and concurrency pending |

Verification uses target builds, serial logs and real hardware behavior. No permanent automated test files or frameworks are to be included in the repository. Temporary manual verification source is removed before commit.

## Release gate

No commit, push, merge, pull request or publication by the assistant without explicit authorization. Before an authorized release, agree the version, run relevant regression tests and report limitations. Keep the original repository untouched.

Dynamic deadlines supersede the provisional 50 ms polling fallback. Main blocks indefinitely without pending work or a submitted deadline. Actual device deadlines and wake sources will be verified during hardware integration.

## Hardware milestone 3.4 — AXP2101

- [x] Board source uploaded (`e83fe8a`); target boot confirmed.
- [x] AXP2101 complete source prepared: rail control, cached battery, deadlines, GPIO IRQ and natural sleep wake.
- [x] Public event documentation and Scheduler ISR wake support prepared.
- [x] Target build and boot; Board and PMU verified.
- [x] Valid battery snapshots (100%, 4170–4171 mV), all seven rails off, periodic deadlines and PowerKeyShortPressed delivery verified by user serial logs.
- [ ] Rail switching, charger transitions and disconnected sleep/wake deferred to peripheral integration.

## Hardware milestone 3.5 — XL9555

- [x] Restricted public API and safe startup configuration prepared.
- [x] Separate temporary read-only SD detect verification prepared.
- [x] Target compilation, startup and configured register readback (successful initialization log).
- [x] SD initially present; removal detected at 21.181 s after boot (YES to NO).
- [ ] SD reinsertion confirmation when integrating SD storage.
- [ ] Output switching verified with respective peripheral drivers.

XL9555 source uploaded (`718c42b`); initial target checks passed. Runtime output switching, concurrent access and disconnected sleep remain deferred.

## Hardware milestone 3.6 — SX1262

- [x] Consumer-owned lifecycle agreed; foundation coordinator unchanged.
- [x] Source prepared: SPI radio, oscillator, configuration, continuous RX, asynchronous TX, bounded CAD, DIO1 wake, cleanup.
- [x] Temporary receive-only verification source prepared.
- [x] Target compilation, consumer-owned initialization and physical SPI communication.
- [x] Received 53-byte packet, RSSI -58 dBm, SNR +13 dB; continuous RX restored (user log 2026-11-28).
- [x] Shared ISR service relocation source prepared after duplicate-install error.
- [x] Regression boot without duplicate ISR error and four packets received after relocation.
- [x] POWER-key regression after relocation (user confirmed POWER button worked).
- [x] RX stability correction source prepared after invalid status, unexpected TX mode and two RX timeout warnings.
- [x] Revised SPI transport, diagnostics and recovery compile and run; five successful recoveries, but persistent invalid responses and approximately 4.05-second RX timeouts remain.
- [x] SPI timing isolation source prepared (1 MHz, 2 us CS setup/hold, full short control-frame history on errors).
- [x] Timing-isolation build compiled and ran through 181.408 s: 12 RX packets, zero diagnostic errors or recoveries at 1 MHz. At 4 MHz with the same CS delays, two invalid IRQ replies occurred by 73.558 s; retries succeeded.
- [x] Production cleanup prepared: retain validated 1 MHz timing, retries and recovery; remove raw SPI trace history, diagnostic counters/API and per-attempt logs. No RTC workaround.
- [ ] Target regression of cleaned radio build.
- [ ] Verify TX, CAD, recovery, shutdown/reinitialization and disconnected sleep during integration.

Next: SD after cleaned radio build regression. The final MeshCore task and adapter are not implemented yet.
