# Development roadmap

**Current milestone:** 3.4 — AXP2101 (source prepared; target verification pending).
**Baseline:** New ESP-IDF project exists in `zebbel/meshcoreWatchUltraV2`, branch `main`. Foundation source verified in GitHub; user confirmed successful target build and watch execution. User supplied a successful ESP-IDF v6.1.1 boot log for V2 with EventBus initialization (64 events, 32 subscriptions) and all five layers. Runtime event delivery on target remains unverified.

Work on one milestone at a time. Agree requirements before implementing that milestone. Keep every completed milestone buildable and test on hardware where appropriate. Update this file with actual results, not expected outcomes.

| Stage | Status | Scope | Exit criteria |
|---|---|---|---|
| 1. Foundation | Completed | Minimal project skeleton, layer coordinators, build configuration, docs | Clean ESP32-S3 build; flash/serial confirms all layer init paths; no legacy dependencies |
| 2. Core | In progress | Typed EventBus, bounded queues, startup barrier, dispatch and idle behavior | Fan-out, ordering, overflow, cross-task publication and startup tests; no busy-spin |
| 3. Hardware | In progress | Integrate individual drivers with consistent public APIs, hardware events, error handling | Per-peripheral smoke tests; safe power/bus ownership; optional failure isolation |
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
- [x] Step 2.3: target build and startup reached; actual deadline waits, cross-task wake and worker handoff remain pending.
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
- [ ] Target build and Board initialization verified.
- [ ] Actual bus transactions and sleep behavior verified with peripheral drivers.

Next hardware component: AXP2101.

## Test record

| Date | Milestone | Test | Result |
|---|---|---|---|
| 2026-11-28 | 1 | ESP-IDF build and run on watch | Passed, user confirmed |
| 2026-11-28 | 2.1 | Host C++17 EventBus tests using FreeRTOS lock/task stubs | Previously reported passed; host test files are no longer part of source delivery |
| 2026-11-28 | 2.1 | Target build, flash and serial startup | Passed; runtime dispatch not demonstrated |

| 2026-11-28 | 2.2 | Startup target build and boot | Passed; release logged; worker synchronization pending |
| 2026-11-28 | 2.3 | Dynamic-deadline Scheduler target build and boot | Startup reached; runtime wake/deadline behavior pending |
| 2026-11-28 | 3.1 | System target build and connected boot | Passed; actual light sleep/wake pending |
| 2026-11-28 | 3.2 | NVS target build and boot | Passed; persistent read/write pending |
| 2026-11-28 | 3.2 | Custom partitions and PSRAM | Boot verified; 8 MiB memory test passed |
| 2026-11-28 | 3.3 | Board target build and boot | Pending |

Verification uses target builds, serial logs and real hardware behavior. No automated test files or frameworks are to be included in the repository.

## Release gate

No commit, push, merge, pull request or publication by the assistant without explicit authorization. Before an authorized release, agree the version, run relevant regression tests and report limitations. Keep the original repository untouched.

Dynamic deadlines supersede the provisional 50 ms polling fallback. Main blocks indefinitely without pending work or a submitted deadline. Actual device deadlines and wake sources will be verified during hardware integration.

## Hardware milestone 3.4 — AXP2101

- [x] Board source uploaded (`e83fe8a`); target boot not yet confirmed.
- [x] AXP2101 complete source prepared: rail control, cached battery, deadlines, GPIO IRQ and natural sleep wake.
- [x] Public event documentation and Scheduler ISR wake support prepared.
- [ ] Target build and boot; verify Board and PMU.
- [ ] Functional rail, battery, IRQ and disconnected sleep/wake verification during integration.

Next: XL9555 after review.
