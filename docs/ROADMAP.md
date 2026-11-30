# Development roadmap

**Current milestone:** 4.5 — native BLE companion, PSRAM, automatic LoRa/BLE, expanded configuration/telemetry and layer-only Main verified on target; final cleanup consolidated, production regression and publication pending. 4.1–4.4 completed and published (4.4 tree `18ea67f4`). 4.6 protocol engine/messaging, 4.7 public application API, 4.8 headless regression follow.
**Baseline:** New ESP-IDF project exists in `zebbel/meshcoreWatchUltraV2`, branch `main`. Foundation source verified in GitHub; user confirmed successful target build and watch execution. User supplied a successful ESP-IDF v6.1.1 boot log for V2 with EventBus initialization (64 events, 32 subscriptions) and all five layers. Runtime POWER-key event delivery verified on target; broader concurrency tests pending. On 2026-11-29 the user verified the SD implementation and cleaned radio RX on local firmware based on `7d9bff4-dirty`; SD source and updated documentation verified in GitHub baseline `1fd883c`. RTC read-only target verification subsequently passed on local `1fd883c-dirty`; RTC source and documentation published by user; GitHub baseline `b24cda0` verified. User subsequently updated GitHub with Bluetooth cleanup; main tree `2c3f444664d6fe37cdb364b3d2070e2a25f64b6e` verified as GPS delivery baseline. Cleanup build is not inferred from publication.

## First major goal — headless MeshCore

The user prioritizes operational MeshCore before watch-specific hardware. Complete the radio, storage, time and companion transport dependencies, then integrate MeshCore. The full five-layer architecture remains unchanged. Stage 4 starts as soon as these dependencies are ready; it does not wait for all of Stage 3.

| Order | Milestone | Component | Status |
|---|---|---|---|
| 1–5 | 3.1–3.5 | System, NVS, Board, AXP2101, XL9555 | Initial target verification passed; deferred integration checks below |
| 6 | 3.6 | SX1262 | Cleaned 1 MHz RX build regression passed; TX/CAD and other integration checks deferred |
| 7 | 3.7 | SD | Initial target verification passed; remaining integration checks deferred |
| 8 | 3.8 | PCF85063A | Read-only target verification and GNSS write/readback passed; rollover and post-sync retention open |
| 9 | 3.9 | Bluetooth | Initial target verification passed; user updated GitHub; cleanup build and integration checks not confirmed |
| 10 | 3.10 | MIA_M10Q | Target UBX stream, 3D fix, UTC and last-release cleanup passed; restart and integration checks open |
| 11 | 3.11 | TimeService | Timeout and successful opportunistic GNSS sync, RTC write/readback and cleanup passed; final report cleanup published by user; specific report replay regression remains open |
| 12 | 4 | MeshCore | In progress; 4.1 verified and published; 4.2 verified (16/16 + 5/5 cleanup); 4.3 non-deferred functional target tests and fixture-free startup passed; user published; 4.4 target checks 43/43; production startup regression pending |

Headless exit criteria: send and receive MeshCore messages over LoRa, connect and communicate with the smartphone companion app over BLE, and retain identity, contacts and settings across restarts. Verify radio/storage coexistence, RTC/time integration and relevant regression behavior. Preserve automatic sleep configuration; actual disconnected sleep/wake remains a functional integration check. Task handoff architecture agreed in 4.2, radio adapter API in 4.3 and storage layout in 4.4; companion pairing procedure remains to be integrated. No display, touchscreen, Buttons, motion, haptics, NFC or audio implementation is required before this goal. Resume those deferred components after headless MeshCore is operational; agree their exact order later.

Work on one milestone at a time. Agree requirements before implementing that milestone. Keep every completed milestone buildable and test on hardware where appropriate. Update this file with actual results, not expected outcomes.

| Stage | Status | Scope | Exit criteria |
|---|---|---|---|
| 1. Foundation | Completed | Minimal project skeleton, layer coordinators, build configuration, docs | Clean ESP32-S3 build; flash/serial confirms all layer init paths; no legacy dependencies |
| 2. Core | In progress | Typed EventBus, bounded queues, startup barrier, dispatch and idle behavior | Fan-out, ordering, overflow, cross-task publication and startup tests; no busy-spin |
| 3. Hardware | In progress | Integrate MeshCore prerequisites first; defer remaining watch hardware until after Stage 4 | Per-peripheral smoke tests; safe power/bus ownership; optional failure isolation |
| 4. MeshCore | In progress | Dedicated unpinned task, protocol, LoRa, storage, BLE companion | Radio RX/TX, companion communication, persistence and headless operation verified |
| 5. Background services | Pending | Remaining GPS policies, position sync, notifications | GPS acquisition/retry and RTC/time/position behavior verified; task ownership tests |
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
- [ ] D033: System VBUS sleep-lock policy built on target; user reports USB reconnection still fails. Retain policy; enumeration remains open; actual disconnected sleep deferred to 4.6.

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
- [x] SPI transactions verified with SX1262 and SD; basic coexistence passed.
- [ ] Disconnected sleep and sustained concurrent SPI access verification pending.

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
| 2026-11-29 | 3.6 | Cleaned radio build RX regression with SD | Passed for observed RX/status checks; no radio errors reported |
| 2026-11-29 | 3.7 | Target compile and boot | Passed after explicit CardInfo conversion fix |
| 2026-11-29 | 3.7 | Named requests, release safeguards, sessions, file operations | All reported checks passed |
| 2026-11-29 | 3.7 | Last release, remount and persistent access | Passed; three mounts, each approximately 270 ms |
| 2026-11-29 | 3.7 | Card removal while mounted | Passed; access rejected, last release cleaned up, radio remained in RX |
| 2026-11-29 | 3.7 | Boot without SD | Passed; requests return ESP_ERR_NOT_FOUND; no power-on/mount reported; radio receives packets |

| 2026-11-29 | 3.8 | Target compilation, RTC probe, status, invalid timestamp rejection, shutdown/reinit and progression | Passed; write test disabled; four five-second progression checks passed |

Verification uses target builds, serial logs and real hardware behavior. No permanent automated test files or frameworks are to be included in the repository. Clarified D034: retain the isolated manual verification source and optional build integration; explicit CMake opt-in is required. Remove test-only code from production components.

## Release gate

No commit, push, merge, pull request or publication by the assistant without explicit authorization. Before an authorized release, agree the version, run relevant regression tests and report limitations. Keep the original repository untouched.

Dynamic deadlines supersede the provisional 50 ms polling fallback. Main blocks indefinitely without pending work or a submitted deadline. Actual device deadlines and wake sources will be verified during hardware integration.

## Hardware milestone 3.4 — AXP2101

- [x] Board source uploaded (`e83fe8a`); target boot confirmed.
- [x] AXP2101 complete source prepared: rail control, cached battery, deadlines, GPIO IRQ and natural sleep wake.
- [x] Public event documentation and Scheduler ISR wake support prepared.
- [x] Target build and boot; Board and PMU verified.
- [x] Valid battery snapshots (100%, 4170–4171 mV), all seven rails off, periodic deadlines and PowerKeyShortPressed delivery verified by user serial logs.
- [ ] Rail switching, charger transitions and disconnected sleep/wake deferred to peripheral integration. SD rail lifecycle reported successful in milestone 3.7; physical rail measurements not performed.

## Hardware milestone 3.5 — XL9555

- [x] Restricted public API and safe startup configuration prepared.
- [x] Separate temporary read-only SD detect verification prepared.
- [x] Target compilation, startup and configured register readback (successful initialization log).
- [x] SD initially present; removal detected at 21.181 s after boot (YES to NO).
- [x] SD presence/removal and absent-card startup verified again during SD integration.
- [ ] Runtime SD reinsertion confirmation during integration.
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
- [x] Revised SPI transport, diagnostics and recovery compile and run; five successful recoveries, but persistent invalid responses and approximately 4.05-second RX timeouts remain in that diagnostic build.
- [x] SPI timing isolation source prepared (1 MHz, 2 us CS setup/hold, full short control-frame history on errors).
- [x] Timing-isolation build compiled and ran through 181.408 s: 12 RX packets, zero diagnostic errors or recoveries at 1 MHz. At 4 MHz with the same CS delays, two invalid IRQ replies occurred by 73.558 s; retries succeeded.
- [x] Production cleanup prepared: retain validated 1 MHz timing, retries and recovery; remove raw SPI trace history, diagnostic counters/API and per-attempt logs. No RTC workaround.
- [x] Target RX regression of cleaned radio build during milestone 3.7. Received packets with SD mounted and without an SD card; no invalid replies, timeouts or recovery reported in supplied logs. Basic coexistence verified, not simultaneous stress testing.
- [ ] Verify TX, CAD, recovery, shutdown/reinitialization and disconnected sleep during integration.

The MeshCore task is introduced in 4.2; radio adapter remains deferred to 4.3.

## Hardware milestone 3.7 — SD

**Status:** Initial hardware verification passed; remaining functional integration checks deferred.

- [x] Generic SD component with explicit named-consumer `request`/`release` agreed and implemented (D022).
- [x] Static consumer registry, duplicate/unmatched rejection, consumer-specific recursive sessions and standard VFS access prepared.
- [x] First request mounts and powers on; last release unmounts and powers off. No automatic formatting, remount, production polling or application data policy.
- [x] Initial build failure in CardInfo aggregate initialization corrected using explicit integer conversions.
- [x] ESP-IDF v6.1.1 target build and boot confirmed by user log (app `7d9bff4-dirty`, build 2026-11-29 10:41:21).
- [x] Card information verified: 31,914,983,424 bytes, 512-byte sectors. Three successful mounts, each approximately 270 ms from power-enabled log to mounted log.
- [x] Duplicate request, unregistered session, cross-consumer nesting, release during session and unmatched release rejected; two independent consumers and same-consumer nested sessions verified.
- [x] Fresh verification directory, write/flush/fsync, append, exact read, rename and deletion all passed.
- [x] Releasing one consumer leaves the second able to access the mounted filesystem; final release unmounts and reports power disabled. Remount and persistent request passed.
- [x] Periodic verification-only root access succeeded through 152.533 s; radio RX and status remained healthy in the supplied logs.
- [x] Physical removal detected at 157.543 s; session returns ESP_ERR_NOT_FOUND, last release unmounts and reports power off at 157.553 s; radio still receiving at 162.393 s.
- [x] Boot without card: initial and persistent requests return ESP_ERR_NOT_FOUND, no SD power/mount reported, normal radio operation and RX packets at 12.193 and 14.863 s. Temporary verification prints FAIL because those checks assume an inserted card; expected behavior in this scenario.
- [ ] Historical cleanup checklist superseded by D027; earlier verification is replaced by the current hardware test, not accumulated.
- [ ] Runtime reinsertion and new explicit request after removal.
- [ ] Cross-task access, lifecycle contention and session serialization with real consumers.
- [ ] Sustained SD writes alongside LoRa traffic; assess session-wide SPI gate latency and packet loss if necessary.
- [ ] Disconnected automatic light sleep/wake with SD mounted and subsequent filesystem access.

The supplied verification runs in Main, so it demonstrates serialized logical ownership, not actual multi-task concurrency. No production changes required based on the submitted logs. No battery measurements required at this stage. See SD.md and D022 for interface and failure policy. Remaining checks may be performed during actual application integration.

## Hardware milestone 3.8 — PCF85063A

- [x] RTC hardware interface, ownership and future TimeService synchronization agreed (D023).
- [x] RTC source prepared: non-destructive init, shutdown, status, UTC conversion, validated writes and static mutex.
- [x] Temporary RTC-only verification prepared; previous SD/radio checks removed under D024; write test opt-in.
- [x] ESP-IDF 6.1.1 build and target startup; RTC status, invalid timestamp rejection, shutdown/reinit and progression passed.
- [x] Existing calendar preserved; write verification disabled.
- [x] GNSS-based write/readback passed during 3.11 (both clocks 1795967150).
- [ ] Calendar rollover verification pending.
- [ ] Post-sync restart retention verification pending.
- [ ] Disconnected light sleep and RTC retention; SD/radio integration regressions remain deferred under their own milestones.
- [ ] Historical deletion rule superseded by D027; retain current verification source and disable it for production.
- [x] Minimal TimeService implemented in 3.11 (D026/D029); periodic correction and external phone command integration still require target checks.

User serial log, 2026-11-29: ESP-IDF 6.1.1, app `1fd883c-dirty`, compiled 11:22:52. Target build and boot passed; RTC accessible at 0x51, OS=0, STOP=0, valid calendar. Invalid timestamp rejected; existing time preserved (write test disabled). Shutdown/reinit passed. UTC advanced from 1795947791 to 1795947811 over 20.040 seconds of logged elapsed time, with four successful five-second progression checks. This demonstrates short-term progression, not clock accuracy or disconnected sleep behavior.

**Status:** Initial read-only hardware verification passed. Remaining tests deferred to time-source/application integration. No production code corrections required based on the supplied log.

## Hardware milestone 3.9 — Bluetooth

- [x] Shared multi-consumer requirements agreed (D025); production core and independent static binary transports implemented.
- [x] Initial ESP-IDF 6.1.1 build; fast/slow advertising, secure pairing, MTU 517, bond persistence and both A/B RX and TX submissions observed.
- [x] B release/reactivation with A remaining connected and generation unchanged.
- [x] Fix2 ordered teardown and Fix3 matching NPL event deinitialization implemented; runtime allocation enabled. Two Fix3 restart/reconnect cycles passed without reboot, stable heap (307603 B stopped, 263991 B restarted); A echo submitted after cycle 2.
- [x] Modem sleep mode 1 with main XTAL retained: target build and both transport submissions passed, warning eliminated. USB PM lock observed; user reported `LS=1 lock=0` on battery. Actual sleep residency not established.
- [x] Production driver cleanup prepared: verbose lifecycle success traces removed, functional fixes preserved. User confirmed GitHub update and requested retention of current manual verification source/integration (D027).
- [ ] Cleaned target reconfigure/build/flash and foundation smoke test not confirmed; user has already updated GitHub.
- [ ] Deferred transport checks: exact peer receipt, inactive-service rejection, maximum 258-byte transfer, ordering and congestion.
- [ ] Deferred lifecycle checks: additional restart cycles with modem sleep, post-restart B echo, stop while advertising/immediately after request.
- [ ] Deferred power integration: disconnected advertising and actual sleep residency; physical current measurement unavailable and not required for milestone 3.9.
- [ ] Stage 4: actual MeshCore companion interoperability.

**Status:** Initial hardware verification passed; user confirmed GitHub update. Remaining checks explicitly open, not claimed as passed. See Bluetooth.md for detailed evidence and SDK profile. Proceed to 3.10 GPS.

## Milestone 3.10 — GPS

- [x] D028: native UBX, on-demand GPS lifecycle, named consumers; TimeService and position/tracking consumers own acquisition policy. No automatic GPS startup, no direct RTC/system-clock updates.
- [x] GPS component, UART1 worker, volatile CFG-VALSET, bounded UBX parser, NAV-PVT snapshot/quality and cached history, ownership, shutdown/restart and active-only PM lock prepared. No SDK config changes.
- [x] Host C++17 UBX parser checks compiled with warnings-as-errors and ASan/UBSan; exact CFG payload/checksum, corrupt/oversize/fragmented/back-to-back frames, independent UTC/position, calendar and signed values verified. Internal test harness excluded from delivery.
- [x] GPS-only manual verification replaces BLE verification under D024/D027. Current manual source remains tracked; automatic source-presence build integration restored.
- [x] ESP-IDF 6.1.1 initial verification build and foundation startup; default rail off confirmed in user log.
- [x] UART1 38400, CFG-VALSET ACK, 40 NAV-PVT frames, zero reported errors, active GPS PM guard and 5428 B internal heap delta in user log.
- [x] Offline verification target build, automatic source-presence inclusion and NVS checkpoint recovery passed. At 14:47 the saved run 1 report was INTERRUPTED after two requests; reset cause unknown.
- [x] Cleanup prepared: removed two successful driver setup traces, preserved production functionality and retained offline manual verification/CMake.
- [x] Valid UTC and 3D position acquired outdoors during 3.11; completed NVS report retrieved after success.
- [ ] Completed report recovery after a subsequent reboot and independent position tests remain open.
- [x] Initial named ownership, invalid/duplicate request and unmatched release checks passed.
- [x] Final release reported rail/UART/sleep guard off, owners 0 and cached UTC not current during 3.11.
- [ ] Restart, fault recovery and further heap/task observations remain open.
- [ ] Concurrent consumer calls, receiver stream interruption, BLE/radio coexistence and disconnected sleep after release; target power/lifecycle regressions during integration.
- [x] TimeService policy and RTC write/readback implemented in 3.11, not part of this driver.
- [ ] PPS, GNSS-specific power-saving modes and live tracking remain deferred.

**Status:** initial transport, outdoor GNSS acquisition and final release passed. See 3.11 for subsequent evidence; remaining GPS integration checks are open. See MIA_M10Q.md and D028 for the earlier transport verification.

## Milestone 3.11 — TimeService

Implemented D023/D029: RTC restore, periodic correction, UTC validity, monotonic deadlines, GPS policy and phone mailbox. Successful GNSS UTC and RTC write/readback verified; post-sync restart retention remains open. Defer smartphone command integration to Stage 4. Calendar rollover and disconnected sleep still require verification.


**3.10 naming follow-up:** GPS hardware component is now `MIA_M10Q`; public namespace remains `hardware::gps`. User confirmed GitHub update; renamed component built and exercised in the TimeService Fix1 target log. Deferred tests unchanged.

### 3.11 implementation follow-up

- [x] TimeService policy agreed (D029); source, coordinator, CMake and boot-triggered offline verification prepared.
- [x] ESP-IDF 6.1.1 build and startup on fb81940-dirty after Fix1 (`std::min<uint32_t>` for target integer types).
- [x] RTC restoration: equal RTC/system epoch 1795965998 in user log.
- [x] RTC write/readback with real GNSS UTC.
- [ ] >2 s correction and invalid/unavailable handling.
- [x] Immediate verification GPS request; 60.010 s acquisition timeout, last-release success, doubled 120 s next timeout and one-hour retry scheduled (3599 s remaining).
- [x] Successful 23-hour deadline scheduling and verification hold cleanup.
- [ ] Actual subsequent hourly retry and 23-hour execution.
- [x] Previous NVS checkpoint recovered on reboot (reset reason 11); new attempt started.
- [x] Completed offline success report retrieved after completion.
- [ ] GNSS UTC without position fix and completed report recovery after a later reboot.
- [ ] Smartphone authorization/transport integration in Stage 4; regression and sleep behavior.

### Outdoor target results and final cleanup — 2026-11-29

- [x] Fix1 target build and startup, timeout handling, previous checkpoint recovery and continuous verification hold after TimeService release.
- [x] Outdoor run (`fb81940-dirty`, ESP-IDF 6.1.1, compiled 16:36:40, ELF `59ca99d51...`): first eligible UTC 526.182 s, 3D fix, 8 satellites used at shutdown, 526 NAV-PVT frames, zero checksum/oversize/UART errors. Receiver tAcc 1033 ns; system-clock accuracy not independently measured.
- [x] Opportunistic synchronization after the normal 60 s timeout; system and RTC equal 1795967150, no RTC write pending, all reported errors ESP_OK.
- [x] Reset adaptive timeout to 60 s, failure count to zero, scheduled next sync in 23 h; final GPS owners 0, receiver/UART/sleep guard off.
- [x] Current and completed offline reports retrieved after success. Repeated 30 s replays were the same run, not new GPS acquisitions.
- [x] Final verification-only cleanup prepared: no periodic report replay or deadline after finish; print prior reports at boot and final current report once. Preserve all prior source integration, Fix1 and production synchronization policy.
- [ ] Final cleanup target reconfigure/build/flash; verify report prints once at completion and once per saved key on next boot.
- [ ] Periodic RTC correction, invalid RTC/system recovery, failed RTC write repair, actual hourly retry and 23-hour execution, post-sync reboot retention, GPS restart and UTC without position fix, smartphone integration and sleep/coexistence regressions.

**Status:** core TimeService and GNSS hardware verification passed; user subsequently published final cleanup (cd43444 baseline); specific final report replay regression remains open. No mandatory 3.12 GNSS debugging milestone: outdoor success resolves the immediate reception concern, though additional signal/UTC diagnostics remain optional. The single 526 s acquisition exceeded the 300 s valid-clock production cap; keep existing limits and reevaluate only with further practical evidence. Next: Stage 4 MeshCore integration. See TimeService.md and D029.

## Stage 4 — headless MeshCore implementation milestones

User approved the staged plan and 4.1/4.2 architecture decisions, including future UI data and message access. Agree each later milestone separately.

| Step | Scope | Acceptance gate | Status |
|---|---|---|---|
| 4.1 | Native upstream port | Pinned dependencies, target build, crypto/identity/packet known answers, foundation startup, memory footprint | Target passed (28/28); cleanup published |
| 4.2 | Unpinned MeshCore task and scheduling | Startup barrier, bounded commands, wake/deadline behavior, overflow, cross-task events, stack | Target passed (16/16 + 5/5 cleanup); published |
| 4.3 | SX1262 adapter | RX/TX/CAD, airtime, IRQ wake, TX timeout and recovery, restart | Non-deferred target tests and production startup passed; published |
| 4.4 | Identity and persistence | NVS retained key, secure entropy, SD settings/contacts/channels and batch retry, radio coexistence | Target 43/43 and production startup passed; published; first-use generation and RF contention not demonstrated |
| 4.5 | Native BLE companion/configuration | Automatic LoRa/BLE, PSRAM runtime, official app discovery/pairing, configuration, contacts/channels, time, restart, battery sleep | Initial target 9/9; corrected target and app save/telemetry passed; restart, persistence and battery/USB functional tests user-confirmed; final production regression pending |
| 4.6 | Protocol engine and messaging | Real advertisements/direct/channel messaging, ACK/retries, paths, clock integration, offline queue and official app messaging; independent RF and busy-channel tests | Pending |
| 4.7 | Public application API | Owner commands, coherent snapshots, message events and simultaneous consumers | Pending |
| 4.8 | Headless regression | Sustained radio/BLE/storage, GPS/RTC, task and sleep/wake, fault isolation | Pending |

4.1 verification was the single source-presence manual test; replaced by 4.2 task verification. No production peripheral changes or upstream modifications. The reference dependencies and compatibility APIs were inspected; independent fixture values checked in host Python. The user subsequently supplied a successful ESP-IDF target build and runtime log with Fix1; 28/28 checks passed. See [MeshCorePort.md](MeshCorePort.md) and D030.

### 4.1 target test record — 2026-11-29

- [x] Fix1: upstream include path SYSTEM PUBLIC resolves the consumer-side reorder warning; no upstream edits.
- [x] ESP-IDF v6.1.1 target compile, flash and boot (`cd43444-dirty`, build 17:31:40, ELF SHA256 prefix `f9d04759d`).
- [x] Foundation startup including valid RTC/TimeService and Startup barrier release.
- [x] All 28 known-answer crypto, identity, packet and packet-pool checks passed, zero failures.
- [x] Runtime 260 ms; internal heap 350783 B before, 348419 B after (2364 B retained); minimum 318752/316388 B; PSRAM 8385304 B unchanged. Retained pool/backend allocations are not a leak measurement.
- [x] Loaded application segment payload sum 478852 B; full image/production footprint not measured with `idf.py size`.
- [x] Cleanup consolidates original delivery + Fix1 without source changes, retains one-shot verification and records evidence.
- [x] User published 4.1 cleanup; main `8dc9beb` and exact submodule gitlinks verified.
- [ ] Secure production entropy, full protocol runtime, repeated crypto/stack measurements, validated untrusted packet handling, network interoperability and remaining headless checks in later milestones.

**4.1 acceptance gate passed.** No additional code changes indicated by this target log. 4.2 target tests subsequently passed. See [MeshCorePort.md](MeshCorePort.md) and D030.

## 4.2 — MeshCore task and scheduling

- [x] User approved task, mailbox, scheduling, genuine readiness event, future UI access principles and comprehensive architecture rewrite.
- [x] Static unpinned task, independent readiness/status, bounded value-copy queue and retained notification/monotonic wait infrastructure prepared.
- [x] Original manual verification replaced with guarded task fixture; no production test commands, no new peripherals, no upstream modifications.
- [x] ARCHITECTURE.md rewritten to describe actual current design and explicit future contracts.
- [x] Temporary C++17 host compilation with warnings as errors, both fixture-enabled and fixture-free; threaded stub simulation 16/16 checks in four runs. CMake fixture selection checked for matching/replaced/absent source using a stand-in registration macro. No real RTOS timing, stack or heap measurement claimed; no host test artifacts delivered.
- [x] ESP-IDF v6.1.1 target build, flash and startup with original fixture (user log below).
- [x] Observe Startup barrier and distinct worker, real MeshCoreReady event delivered in Main, command rejection before readiness, deterministic queue exhaustion, copied payloads/FIFO, retained and blocked-wait notifications, absolute deadline wake, idle blocking and counters.
- [x] Record stack/heap measurements and foundation/TimeService startup regression.
- [x] Cleanup source prepared: remove temporary fixture macro, header, CMake detection, commands, gate, subscriber and instrumentation; retain the production queue and scheduling path. The current manual verification checks only public readiness/error, accepted readiness notification, empty command accounting and stack reserve. Delete the obsolete header locally when applying the ZIP.
- [x] Cleanup host compilation with warnings as errors, verification-present and verification-free; normal status simulation 5/5 once, verification-free ready with zero command counters, simulated rejected readiness publication 4/5 with the expected single failure while readiness remains true. Stub-only checks, not target results.
- [ ] Cleanup target build and public status verification (expected 5 checks), then verification-free production startup regression (move the manual source out and reconfigure). Restore the tracked manual source afterward.
- [ ] User publication after cleanup regression.

### 4.2 target test record — 2026-11-29

User supplied successful ESP-IDF v6.1.1 build/boot (`8dc9beb-dirty`, build 19:06:04, ELF SHA256 prefix `7f38ed293`). Worker creation at 1098 ms; Startup release and verification start at 1108 ms; completion at 2378 ms (1270 ms elapsed). All 16 instrumented checks passed, zero failures:

- Initialization after Startup release; worker entered barrier before release; distinct task identity; command rejected before readiness; genuine MeshCoreReady event dispatched in Main.
- 16 accepted while gate closed; full queue rejection without overwrite; all accepted processed; FIFO; copied payload ownership; retained pre-wait notification and command wake.
- Early wake preserves absolute deadline; timeout without another command (within 250 ms test tolerance); idle blocking for 400 ms; at least 4096 B stack headroom; command accounting.

Accepted 18, processed 18, rejected 2 (intentional pre-ready and full queue), pending 0. Minimum free worker stack 15280 B of 16384 B (1104 B observed use); internal heap free 334607 B at completion. Foundation PSRAM, power configuration, EventBus, NVS, Board, AXP2101, XL9555 and valid RTC/TimeService startup observed. No full workload stack claim, precise deadline latency measurement, long-duration idle claim or disconnected light-sleep proof. No source changes indicated by the original target run; cleanup removes the temporary test path and must be recompiled on target. See D031 follow-up and MeshCoreTask.md.

No actual MeshCore engine, radio, BLE or identity activation is part of 4.2. Full upstream deadline integration remains open in 4.5; functional disconnected sleep/IRQ wake deferred to 4.6. See [MeshCoreTask.md](MeshCoreTask.md), ARCHITECTURE and D031.


### 4.2 cleanup target record — 2026-11-29

User supplied successful ESP-IDF v6.1.1 boot, `8dc9beb-dirty`, compile 19:13:20, ELF prefix `172258b7e`. All five public-status startup regression checks passed: ready, no initialization error, readiness event queued, zero commands, stack reserve. Stack minimum free 15680 B; internal heap free 335119 B. User confirmed publication. This is not a repeat of the original 16 instrumented checks or a disconnected sleep test.

## 4.3 — SX1262 radio adapter

Approved 2026-11-30. Implement owner-only `mesh::Radio` adapter over existing SX1262, functional asynchronous configure/start/stop/restart mailbox commands and synchronized radio snapshots. Preserve existing driver and SPI timing. No production boot activation, raw-packet application API or protocol engine. Stage-specific raw drain, IRQ wake and hardware TX deadline; bounded CAD and explicit fault isolation. Target fixture uses real lifecycle APIs and temporary weak owner hook (remove at cleanup); default RX-only. See D032 and RadioAdapter.md for verification procedure and constraints.

Host verification: GCC C++17 `-Wall -Wextra -Werror` adapter tests with driver/interface stubs passed configuration, RX/CRC, pending RX, CAD cache/busy/error, TX completion/failure/timeout/abort, rollback and restart. Worker, coordinator and fixture translation units compiled against interface stubs. Weak reference and strong fixture symbol inspected. No real ESP-IDF compilation, RTOS timing, RF output, hardware sleep or coexistence tested here. Target gates: lifecycle, reference airtime/score, raw byte comparison on isolated peer, CAD busy/free and timeout/abort, extended RX, actual disconnected light sleep wake, POWER/RTC and shared SD coexistence. Full upstream dispatcher failure deadline policy, reliable mid-packet indication and optional noise-floor/AGC remain open. No repository write.


### 4.3 target evidence and D033 follow-up (2026-11-30)

Windows build passed after Fix1 header rename (`63d5560-dirty`, ESP-IDF 6.1.1, compile 13:09:09, ELF `a0f258700...`). Lifecycle 10/10; owner airtime/score/invalid-TX/CAD checks separately passed. CAD free, zero CAD errors, RX restored. Minimum free worker stack 14592 B of 16384 B. Restart logged GPIO47 conflict (reset GPIO configured again); separate correction pending. User log through 367.016 s: ten raw packets, 46–158 bytes, RSSI -97 to -90 dBm, SNR 8.75–12.50 dB, three POWER events, RX errors=0, TX=0. No GPIO wake evidence: last wake mask 0x1 (undefined). Extended RX beyond this sample, strict controlled byte comparison, actual TX/abort/timeout/busy-channel tests and SD coexistence remain pending.

USB reconnection with automatic light sleep enabled failed on Windows, even after POWER-key workaround. User confirms disabling automatic light sleep restores reconnection. D033 restores automatic light sleep and adds a System lock driven by cached PMU charger state. Host GCC C++17 `-Wall -Wextra -Werror` compilation and simulated Main/PMU/PM lock checks passed with and without verification: USB, battery and invalid startup states, ten successive transitions/repeated samples per run, balanced acquire/release and no pre-Startup loop execution. Actual ESP-IDF build, VBUS wake, USB enumeration and sleep residency remain unverified. No SDK USB reset/re-enumeration or persistent test data introduced. See DEVELOPMENT and D033. No repository write.

### 4.3 local TX/abort target record and remaining gates (2026-11-30)

- [x] Local TX: user log ESP-IDF 6.1.1 `63d5560-dirty`, ELF `704b4b51e...`; lifecycle 10/10, free CAD; TX start 1685 ms, success with RX restored 2015 ms; sent=1/errors=0/timeouts=0, two subsequent RX packets (57 and 60 B).
- [x] Explicit abort: ELF `86decf484...`; lifecycle 10/10, free CAD; abort/restored RX at 1697 ms, two subsequent RX packets. Minimum free worker stack 14592 B.
- [x] GPIO47 redundant output reservation correction, target restart/no-warning (POWER regression passed in earlier RX run).
- [x] Forced 10 ms hardware TX timeout after correction, actual timeout IRQ, accounting and RX restoration; software-deadline fallback remains simulated.
- [x] Shared SD read-only sessions and release; 13 actual RX during mounted window, zero reported RX errors. Bulk reads/precise simultaneous SPI contention still unverified.
- [x] Cleanup source prepared: removal of all temporary test paths; delete obsolete files in the local checkout when applying overlay.
- [x] Final fixture-free target startup regression.

D033 target build passed (VBUS guard startup log), but user confirmed USB device recognition still fails after disconnected sleep. Retain System VBUS policy; USB enumeration is open, not a 4.3 gate. User approved postponing disconnected battery light-sleep/IRQ verification to 4.6 using the official BLE app and independent evidence of actual sleep; raw peer-byte verification and busy-channel tests defer to 4.5 when suitable RF peer available.

Final verification package host checks: reconstructed SX1262 source matched published Git blob `2fa6af03c0add363b85560c7a738385991623ed6` at `63d5560...`. GCC C++17 `-Wall -Wextra -Werror` compiled actual changed driver, adapter, worker and verification source with temporary interface stubs. Driver/adapter simulated SPI tests exercised initial reset configuration failure/retry, repeated stop/restart with one reset-output reservation, normal airtime-derived TX, success/abort and busy rejection. Full fixture host simulation exposed restart-observation race; corrected by one-shot arm/wake after Main verifies restart. Post-fix runs covered RX-only, hardware timeout flag, absent flag/software deadline, busy CAD skip, SD 16 rounds and 1 MiB pattern, absent card/file, no traffic, corrupt file and one retained release retry. Host tests use synchronous mocked mailbox, virtual clock/SPI/SD APIs and real host file reads, not target RTOS, hardware SPI, SD card or RF proof. No host files in package. Target tests pending.

### 4.3 final target evidence and timeout retest (2026-11-30)

- [x] ESP-IDF 6.1.1 build `72ba0ed61...` and lifecycle 10/10, worker free stack 14624 B.
- [x] GPIO47 correction: restart without redundant reservation warning.
- [x] Basic SD coexistence: 16/16 root-only sessions, 13 raw RX, 0 reported RX errors, clean release/unmount/power-off. Bulk file absent; sustained data/precise simultaneous SPI contention not established.
- [x] Hardware TX timeout correction target retest and normal TX regression passed.

The 10 ms forced TX retest on ESP-IDF 6.1.1 returned `A6 A6 02 00` on all three original IRQ reads. One STDBY_RC transition allowed the strictly validated reread to return 0x0200. TX terminal=4, RX restored=1, sent=0, errors=1, timeouts=1; later a 46 B packet was received. The subsequent normal TX regression started at 1688 ms, completed/restored RX at 2018 ms, terminal=2, sent=1/errors=0/timeouts=0, followed by a 92 B packet. Both runs passed lifecycle 10/10 with 14624 B free worker stack and no GPIO47 conflict. Local TX completion is not independent peer reception.

### 4.3 production cleanup (2026-11-30)

The production cleanup removes `hardware/hardware/HardwareVerification.cpp`, the weak owner hook, the one-shot test wake, fixture friend and forced-timeout helper, temporary SD checks, conditional CMake selection/definitions and test-only dependencies, and raw IRQ-byte diagnostics. Preserve dedicated GPIO47 reset configuration, bounded STDBY_RC/validated timeout recovery, useful terminal-error logs, ordinary airtime-derived TX, owner mailbox/notification/deadline behavior, raw RX drain/statistics, and System VBUS policy. No automatic radio/SD activation, test TX, simulated events or test polling at startup. The raw-stage drain deliberately discards frame contents after updating statistics; full protocol handling comes in 4.5.

Cleanup host regression: actual production driver, adapter, worker, application coordinator, System and hardware coordinator compiled with GCC C++17 `-Wall -Wextra -Werror` against temporary interface stubs. Driver simulation passed 12 terminal scenarios plus abort/CAD/restart/RX assertions. Adapter checks passed off/unconfigured startup, select, reset failure/retry, four restarts, invalid send, busy CAD rejection, unchanged airtime-derived timeout, successful TX, RX, abort, software-deadline accounting and stop. Actual worker/coordinator code under synchronous simulated scheduling passed radio-off startup, indefinite idle wait, mailbox configure/start, raw RX drain, restart and stop. VBUS guard passed USB, battery and invalid startup and ten repeated/transition samples per run. Symbol/source scans found no temporary owner verification path. These are host control-flow/interface checks only; no ESP-IDF target build or actual RTOS, RF, SD or sleep evidence for the cleanup build. No host files are included.

- [x] Cleanup source and documentation prepared; no test source or test-only integration in overlay.
- [x] Applied overlay and deleted obsolete fixture/header files (user cleanup build).
- [x] ESP-IDF clean production startup on watch, ELF `54802d076...`; no test logs or automatic radio activation.
- [x] User published; GitHub tree `883e9a82a92352dbea187b7713b042fbdaebe308` verified, no assistant repository write.

Deferred: actual peer payload verification and busy-channel RF in 4.5, disconnected sleep via BLE in 4.6, USB re-enumeration open, sustained SD stress when storage requires it. See RadioAdapter.md and D034.

## 4.4 — Identity and persistent storage (D035)

- [x] User approved NVS identity and all mutable SD records in `/meshCore/`, 30-minute compile-time shared batch, RAM-first changes, no temporary files/backups/checksums/recovery. Clarified D034 restore isolated verification file and remove production test logic only.
- [x] Baseline tree `883e9a82a92352dbea187b7713b042fbdaebe308` inspected; local 4.3 source files matched published Git blobs; submodules unchanged.
- [x] Prepared native RNG adapter, NVS identity store, SD serialization, 200 contacts, 16 channels, independent dirty flags and owner-only RAM mutation, worker deadline integration and revision-checked snapshots. No new task or production polling. Radio remains off until explicitly started.
- [x] Restored opt-in `HardwareVerification.cpp`, excluded from normal build; disposable-card write test separately opt-in.
- [x] Host C++17 `-Wall -Wextra -Werror` compilation of actual changed translation units against temporary interface stubs (read-only and write fixture modes). Actual storage source using host filesystem with simulated SD/NVS passed 25 scenarios: first-use NVS commit and repeat load, wrong-size/key mismatch/read/commit failures, missing SD/reload, default initialization, RAM-first updates, exact binary sizes and round-trip, no-op/clean idle, deletion, bounds, 200-contact capacity, card removal/replacement/retry, partial file failure and release retry, truncated file rejection. The identity implementation in this simulation is a mock, not real Ed25519. DRBG state/update output (80+32 bytes with deterministic simulated entropy) matched independent Python HMAC-SHA256 reference; no target entropy claim.
- [x] Actual worker/coordinator synchronous host simulation: startup with card, missing card then explicit reload, corrupt identity fault; copied commands, revision checks, 16-entry queue bound, radio-off selection, explicit RX/stop, deadline and removed-card batch retry, indefinite clean idle. Mocked radio/RTOS, not real timing or RF evidence.
- [x] Revised 4.4 before first installation: remove all MeshCore BLE PIN fields, commands, serialization and fixture checks. Hardware/Bluetooth retains authentication ownership; settings v1 now exactly 45 bytes. Host GCC C++17 warning-as-error compilation (including both fixture modes), all 25 storage/identity scenarios at each of 1800 s and 15 s, and worker simulations (normal, missing SD/reload, invalid identity) rerun successfully. Target build remains pending.
- [x] ESP-IDF v6.1.1 build, actual identity signing/ECDH and committed-record match, 15-second SD batch, restart round-trip, missing-card startup (43/43 reported checks across three runs).
- [x] Cleanup audit: the revised implementation already isolates verification in the alternate Main source, with no production test hooks found. Retain the fixture and all production source/build files byte-for-byte; update documentation only. Normal defaults are verification OFF, write fixture OFF and interval 1800 s.
- [x] Cleanup host regression: reran the retained stub-based C++17 warning-as-error compilation, 25/25 storage/identity scenarios at 1800 s and 15 s, normal/missing-card/corrupt-identity worker simulations, three CMake entry-point selection configurations, and compile-time default/override interval assertions. These are host checks, not a second target run.
- [ ] Fixture-free ESP-IDF production build and boot with explicit OFF/OFF/1800 flags. User publication pending.
- [ ] Actual first-use identity generation, on-target corrupt identity/file handling, explicit runtime reload after reinsertion, failed SD save/retry and wrong-card behavior, actual received RF during SD activity and sustained contention, full 1800-second save observed on target. Host simulations are not hardware evidence; carry these forward as appropriate.

Pending from earlier milestones: independent peer RF/busy-channel, actual disconnected light sleep/USB enumeration, sustained shared-SPI contention. NVS identity and unencrypted SD data have no new at-rest security. See MeshCoreStorage.md for target instructions and current limitations.

### 4.4 target evidence — 2026-11-30

All three user-supplied logs are from ESP-IDF v6.1.1, application `883e9a8-dirty`, compiled 16:05:05, ELF SHA256 prefix `339a73f25`. The hardware verification fixture was selected with the shortened 15-second interval and writes enabled. The watch identity was already present in NVS on all three observed boots; no actual first-use key creation is established by these logs.

| Run | Reported checks | Evidence |
|---|---:|---|
| Initial dataset and write batch | 31/31 | Identity loaded, actual signing and nonzero matching ECDH, committed public-key match; clean radio-off startup, selected profile; continuous RX started, settings/contact/channel commands and first dirty deadline retained; one shared batch, dirty=0x00, RAM retained and RX state active afterward |
| Reset, same card | 7/7 | Same public identity, signing/ECDH and NVS match; contacts=1, channels=2, dirty=0x00, fixture restored settings marker and contact/channel fields; radio off |
| Boot without SD | 5/5 | Same NVS identity and crypto checks; ESP_ERR_NOT_FOUND reported, ready with SD loaded=0; rejected radio start and settings edit; no SD mount/power-on log |
| Total | 43/43 | Zero reported failures; repeated assertions across separate runs, not 43 independent features |

Initial load cycle: power enabled at 1288 ms, mounted at 1558 ms, powered down at 1588 ms. Initially contacts=0, channels=1, dirty=0x07. RX started before RAM edits at 2098–2698 ms. The batch ran from SD power-on at 16298 ms to power-off/dirty=0x00 at 16648 ms (350 ms total; 70 ms from mount/request to release, not isolated write throughput). RX observed=0 during the observation window. RX state continuity passed, actual RF reception during SD activity and simultaneous SPI contention did not. Restart loaded contacts=1, channels=2, dirty=0x00 by 1587 ms; summary at 1857 ms. Without card, worker ready at 1286 ms and summary at 1556 ms. All three runs reached foundation and valid RTC/TimeService startup.

Worker minimum reported free stack: 12976 B (initial and no-card), 13120 B (restart), from a 16384 B stack. Initial main heap region 257 KiB and 8 MiB PSRAM memory test passed; the region is not total free heap or peak runtime usage. No new stack-sizing decision. The benign SD CMD5 unsupported response occurred during successful mounts. No target verification of the full 30-minute elapsed interval or disconnected sleep is inferred.

Cleanup delivery preserves all 18 non-documentation files of the tested revised overlay, including the optional fixture and CMake selection. Documentation only is changed. Do not delete HardwareVerification.cpp, erase NVS or use the disposable verification dataset as the real configuration. The user must explicitly rebuild with verification OFF, write fixture OFF, and interval 1800, flash and supply the startup log before publication. No repository write.


### 4.4 production completion — 2026-11-30

User supplied fixture-free ESP-IDF 6.1.1 build `883e9a8-dirty`, ELF `f050da506...`, compile 16:31:06: identity loaded from NVS; same SD serial, one request/release; contacts=1 channels=2 dirty=0x00; worker ready at 1578 ms, radio off, no fixture logs. Initial main heap region 227 KiB (4.4 verification 257 KiB, 4.3 production 298 KiB; not whole-heap measurement). User published, tree `18ea67f4e8d97403d06f680ea4ef60ca0545bc19`. Preserve identity and format. No target first-use key generation, runtime reload or actual packet contention evidence.

## 4.5 — Native BLE companion configuration (D036)

- [x] Revised order, automatic startup and PSRAM policy approved by user.
- [x] Owner runtime explicit PSRAM allocation with fault on failure; static internal task/lock, existing radio and BLE callbacks retained; automatically start both on successful load/reload, independent status/commands.
- [x] BLE adapter and upstream configuration frame subset; hardware-only authentication/PIN, generation-bound transfer, one outstanding submission, contact streaming, bounded waits, time bridge, cached FAT capacity; no messaging yet.
- [x] Isolated verification entry point adapted for auto-start, PIN display, optional one restart, storage regression and PM profiling observation. No test hooks in production.
- [x] Host interface-stub compilation with GCC C++17 warnings-as-errors: companion, adapter, worker, storage, Main bridge, main and both verification modes; 25/25 storage/identity scenarios at 1800 and 15 s; 27 companion scenarios, six worker modes, five actual BluetoothTransport queue/session scenarios (NimBLE stubs), three time bridge scenarios. Host simulated heap/clock/radio and BLE, not ESP-IDF target or actual phone/RF/SD/sleep evidence.
- [x] ESP-IDF target build and auto-start; PSRAM/internal heap/stack measurements, actual BLE discovery/authentication/subscription/MTU 517 and correct app data.
- [x] App settings/channel edits, reconnect, independent BLE stop/restart and extended settings persistence (last two user-confirmed; detailed logs unavailable).
- [ ] Dedicated contact edits, applied phone clock, actual TX-power change, corrected missing SD/runtime reload and target malformed-frame testing.
- [x] Battery-powered disconnected/reconnect operation and USB re-enumeration user-confirmed.
- [ ] Actual successful sleep counts/residency, specific IRQ/POWER wake and battery RF reception remain unverified.
- [ ] Production build with fixture flags OFF and interval 1800; user publication after verification and cleanup.

See MeshCoreCompanion.md for exact commands, test procedure and limitations. Actual LoRa message handling, shared-secret cache, packet pool, offline messages and independent RF verification remain 4.6. No repository write.

### 4.5 expanded configuration correction (D037)

- [x] User-reported app latitude/longitude save unsupported and telemetry request failed. Compare pinned upstream 59 IDs; add 14 local IDs (14,21,38,39,40,41,43,56,58,59,60,61,63,64). Retain previous 16 recognized IDs; 20 network commands deferred, four signing/CLI optional, five disabled. Remote telemetry and full network stats remain deferred.
- [x] Settings v1 read, v2 write on ordinary dirty batch; scope secret owner-only; no identity/contact/channel migration.
- [x] Services owns platform bridge; restore five-layer Main init/loop; no new task/poll.
- [x] Host regressions recorded in MeshCoreCompanion.md, including 30/30 storage at both intervals, 40 companion scenarios, worker/transport/time and radio/temperature checks.
- [x] Corrected target build/startup, complete settings save and telemetry (user-confirmed), v2 persistence/reboot and independent Bluetooth stop/start (user-confirmed).
- [x] Final cleanup: preserve corrected functional sources and isolated fixture; consolidate build-wiring fix and update documentation.
- [ ] Final normal build/startup after cleanup; publication only with explicit authorization. Dedicated contact edit, actual radio reconfiguration/phone clock and PM profiling counts remain deferred checks.

4.6 command backlog: 2,3,7,16,17,18,25,26,27,28,29,36,42,50,52,54,55,57,62,65; implement real message sync, remote telemetry, mesh packet stats, discovery, repeating, path/hash, scopes, tuning, ACK and location advertisement behavior. Optional signing 33–35 and CLI 66 require approval; 19,23,24,37,51 remain disabled.

### 4.5 final cleanup evidence

See MeshCoreCompanion.md for the two target logs and later user-confirmed tests. The corrected build used ESP-IDF 6.1.1, ELF `c791dd82f...`; the final overlay adds no functional changes to the corrected source plus applied build-wiring fix. Default build excludes verification (OFF/OFF/OFF; 1800 s). Final target regression remains pending. Earlier host suites are historical evidence, not rerun in this cleanup; the cleanup uses source identity checks and CMake configuration selection checks. No GitHub write.

Cleanup checks performed: eight combinations of verification/storage-write/restart flags using actual CMake scripts with stub IDF registration (five permitted, three rejected); six interval override cases (15 and 1800 accepted, zero/negative/non-numeric/out-of-range rejected); baseline storage config header compiled with 1800 default and 15 override; all 35 non-documentation files byte-identical to corrected overlay plus build-wiring fix; source scan confines fixture markers/PIN output to alternate entry point and confirms layer-only Main; eight documentation files updated. No target build or earlier host simulation rerun during this documentation-only cleanup.
