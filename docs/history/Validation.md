# Validation and milestone status

[History](README.md) · [Current architecture](../ARCHITECTURE.md)

**Historical Stage 7 baseline:** [`ac206a8d4c77d1401f24616ac5170b930ec51e45`](https://github.com/zebbel/meshcoreWatchUltraV2/tree/ac206a8d4c77d1401f24616ac5170b930ec51e45), user-published after Stage 7. The user accepted Stage 7 for development and explicitly declined further testing. Stage 8 is the next user-owned watch application milestone. Historical status only; see the current Stage 10.7 validation record below.

| Stage | Development status | Evidence / qualification |
| --- | --- | --- |
| 1 Project foundation | Accepted | Native project/ordinary build |
| 2 Core infrastructure | Accepted | Existing Startup/Scheduler/EventBus foundation |
| 3 Hardware foundation | Accepted | Ordinary target startup; detailed records in history |
| 4 MeshCore | Accepted | Native engine and public API; 4.7.4 outgoing history deferred, 4.8 skipped |
| 5 GPS | Accepted | Native startup; outdoor position/phone/RF checks deferred |
| 6 Display, touch and LVGL | Accepted | Native startup and visible EEZ Main confirmed 3 Dec 2026 |
| 7 System power management | Accepted | Native startup and PMU register readback, 3 Dec 2026; physical tests deferred |
| 8 Watch application | Ready | User-owned screen logic/data binding/actions not implemented by documentation |

## Stage 7 target evidence (3 December 2026)

User-supplied successful native boot, ESP-IDF 6.1.1; compile time 19:51:31, app version `5a81bc4-dirty`, ELF SHA prefix `80b896041`. This was the locally built Stage 7 overlay before user publication. Selected log evidence (milliseconds since boot):

| Time | Observation |
| ---: | --- |
| 1305 | 8 MB PSRAM memory test OK |
| 1381 | AXP2101 POWER 2 s IRQ / 10 s cutoff configured and read back |
| 2061 | CST9220 ready, 410×502, wake_only; BOOT button initialized |
| 2161 | PowerService ready, 30 s mesh drain, battery-only confirmed shutdown |
| 2171 | LVGL 9.5.0 ready, 41000 B partial buffer, rendering suspended |
| 2211 | Startup barrier released |
| 2841 | Display awake at 40% commanded brightness |
| 3271 | SD dataset loaded, 199 contacts, 2 channels, dirty=0 |
| 3391 | SX1262 configured 869618000 Hz / BW62500 / SF8 / CR4/8 |
| 3491 | MeshCore task ready, SD loaded, LoRa and BLE active |
| 7791–7801 | BHI260AP ready, Klio kernel 5991, virtual IDs 67 and 52 enabled |

No new startup error observed in supplied log. SD `cmd=5` unsupported line did not prevent successful mount. Stage 6 actual visible screen was user-confirmed; Stage 7 log establishes display command completion, not a separate visual inspection.

### Measured memory after BLE request

| Metric | Stage 6 comparison boot (19:47:51) | Stage 7 boot | Change |
| --- | ---: | ---: | ---: |
| Internal heap free | 199107 B | 198835 B | -272 B |
| Largest internal block | 126976 B | 126976 B | 0 |
| PSRAM free | 7676328 B | 7676328 B | 0 |
| MeshCore Runtime | 646640 B | 646640 B | 0 |

These are startup measurements, not guaranteed maximum runtime memory or stack headroom. No current/power measurement or real sleep-residency result.

### Previous host evidence (not rerun)

Stage 7 reported 161 PowerService/PMU, 441 MeshCore shutdown handshake, 415 WatchUI and 782 LVGL regression assertions (1799 total) with mocked hardware/owners and sanitizer checks. Automatic submodule integration reported 14 local real Git/CMake/Ninja cases using synthetic repos. Host tests do not establish native integration or physical behavior. The user initially saw a missing Bosch LICENSE, applied dependency integration, and later built successfully; boot alone does not demonstrate automatic recovery of every missing submodule or dirty case. Earlier Stage 4 reported 40/40 incremental target checks and historical 307-check development run; details in [production baseline](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/MeshCoreProductionBaseline.md).

## Explicitly deferred physical coverage

Display/touch/button wake and inactivity on battery, USB reconnect/stay-awake, actual 2 s prompt and 10 s cutoff, confirmed graceful shutdown/restart and persistence/recovery, motion/step accuracy and IRQ wake, GNSS acquisition and position sharing, complete phone/RF interoperability, current draw/light-sleep residency and prolonged concurrent operation remain unverified except where prior records explicitly state limited observed evidence. No new physical testing is required to proceed. No claim that register readback proves hardware cutoff. Investigate observed defects during normal use and obtain separate authorization for destructive operations.

## Documentation rewrite

This change only reorganizes technical documentation, based on the published headers/source and prior recorded evidence. No firmware, SDK, generated EEZ, dependency or storage changes; no release version change. Old flat reference files retained to avoid breaking links, with original architecture archived. Documentation checks do not represent firmware regression tests.

## Display inactivity regression (3 December 2026)

After Stage 7 the user reported that the display remained on even with USB disconnected. Source comparison against Stage 6 found the shared charger predicate changed from VBUS good AND NOT VINDPM to VBUS good OR VINDPM. The corrective source overlay restores normal charger detection while keeping conservative USB and PMU shutdown protection separate. Focused host integration: 84 assertions passed with ASan/UBSan and strict warnings, compiling the actual modified PMU, hardware coordinator, System and PowerService sources against mocked SDK/peripherals. All four input-bit combinations, charger events, sampling interval, unchanged key settings, conservative USB lock, cached/fresh shutdown rejection, missing battery, I2C error and unexpected rails were exercised. WatchUI source is unchanged; its existing inactivity condition consumes the restored charger indication. No native build or physical display result is established. Actual PMU bit values and successful physical resolution are not yet established. No new hardware test suite is required; ordinary use will reveal remaining issues.

## Stage 7 display sleep correction — target confirmation

User confirmed display sleep works after the correction; published commit `5d0255e00a7b9d6c8757d06f72d6718f527d2539`. This confirms the observed display behavior, not physical shutdown, conservative guard release, actual CPU light-sleep residency or current consumption.

## Stage 8.1 — host regression (3 December 2026)

Baseline `b8a00b364e71162e57c61457991f152a7371203b` (published living specification, firmware same as corrected Stage 7). The actual new owner and application translation units were compiled in an external C++17 harness, strict warnings with ASan/UBSan, using exact published hardware/service headers and mocked SDK/LVGL/panel/touch/power operations. A separate external policy-free application fixture exercised the same real framework. **23 scenarios, 183,436 assertions passed** (includes repeated mock scheduling, lock and I/O assertions, not 183,436 independent tests). Covers default startup/timeout, wrist and button wake, touch suppression/hold/overflow, charger invalid/disconnect/reconnect including VINDPM-only status, compatibility settings, explicit requested/applied commands and callback deferral, no framework-imposed wake or timeout, owner validation, shutdown suspension/recovery/errors and initialization/render failures. The CMake source-list registration was checked using a stub `idf_component_register`: 8 unique sources, no duplicate legacy hooks; this is not a native ESP-IDF build. Native build, ordinary startup, physical behavior/current and user acceptance remain unverified for 8.1. No test harness or test mode shipped. See [living specification](../WATCH_UI_STAGE8.md).


## Stage 8.1 native evidence and Stage 8.2 host validation (4 December 2026)

User log for `b8a00b3-dirty`, ESP-IDF 6.1.1, compiled 08:05:31: display awake at 2841 ms, MeshCore ready at 3871 ms (257 contacts/two channels; SD/LoRa/BLE initialized), BHI ready 7981 ms. User published `fc94648`, accepted for continuation, and reported wrist wake never worked. Native startup/build verified; individual wake/timeout checks, actual light-sleep residency/current and physical shutdown not independently confirmed.

8.2 against `fc946483b6ef4bd47d6a8b5273b386dd89c2cfc8`: strict host C++17 warnings-as-errors build of the actual EventBus, EventBridge, WatchUI owner and application translation units, with published headers verified by Git hashes and external SDK/panel/LVGL mocks. ASan/UBSan runs: queue 180,247 checks including 50,000 randomized operations, bridge/core 1,017 checks, actual default owner 17 checkpoints/386 checks, independent app 8 checkpoints/216 checks, extracted actual Bluetooth notification function 11 assertions with mock state. CMake stub verifies nine unique WatchUI sources and EventBus dependency, three unchanged Bluetooth sources with private EventBus dependency. Earlier test fixture compile/initial-mode assumptions corrected before final passing runs. No full ESP-IDF or actual NimBLE build here; no physical tests, concurrency stress on target or measured power/stack residency. No external harness retained in firmware. See [Events](../watch_ui/Events.md) and [living specification](../WATCH_UI_STAGE8.md).


## Stage 8.2 native evidence and Stage 8.3 host validation (4 December 2026)

User ESP-IDF 6.1.1 log for `fc94648-dirty` (app compile 09:01:01, SHA prefix `49f59b43a`): display awake 2852 ms, MeshCore ready 3902 ms (263 contacts/two channels; SD/LoRa/BLE initialized), motion ready 8082 ms. Serial reconnect log at 312392 ms without another boot sequence. Internal free before BLE 240931 B and after BLE 196243 B (previous 243459 B / 199191 B); largest after BLE 122880 B (previous 126976 B); unchanged free PSRAM 7676328 B. Startup measurements, not isolated queue size or power measurements. User-published `c972ea3`; wrist-wake issue remains pre-existing. User set inactivity to 5 s.

8.3 against `c972ea3e4637a87b92d1f23effc60aa5506bba48`, approved T-B/G-B: actual six active C++17 translation units compiled with strict warnings and external SDK/peripheral/LVGL mocks. ASan/UBSan timer pool: 161418 checks including 50000 model operations, owner-scoped IDs and all eligibility modes. Actual default owner: 23 wait checkpoints / 175 checks, preserving 5 s inactivity, keys/touch, mock wrist hint, USB hold/invalid sample, settings and exact shutdown recovery. Independent owner: 16 checkpoints / 131 checks, Always asleep, awake-only eligibility, event wake/sleep, work-triggered/explicit generated refresh and shutdown recovery. CMake stub registered 10 unique sources, TimerManager included and obsolete hooks excluded. Pool host size 784 bytes; no native resource or current measurement. Initial fixture syntax/policy setup corrected before passing runs. No native build, physical hardware tests, test harness in delivery or GitHub publication by assistant. See [Timers](../watch_ui/Timers.md) and [living specification](../WATCH_UI_STAGE8.md).

## Stage 8.3 native evidence and Stage 8.4 host validation (4 December 2026)

User native boot log for `c972ea3-dirty`, build 09:42:31, ELF SHA prefix `ce866d1ab`: display awake 2,833 ms/40%, MeshCore ready 3,923 ms, motion sensor initialization 8,043 ms; internal RAM before/after BLE 240,147/195,459 B, both 784 B lower than 8.2, free PSRAM unchanged 7,676,328 B. User published `4adefb45bb7cd33806073632fb22b7a72d3dd62e`.

8.4 against that commit, approved N-B/S-B: strict C++17 GCC warnings and UBSan host runs with actual ScreenManager, TimerManager, EventBridge, WatchUI owner, DisplayPolicy, delivered default application and screen classes, plus the published generated ui.c logic compiled as C with its source-local rename. SDK/peripheral/LVGL behavior is mocked, not native. Queue route model: 159,542 checks / 50,000 randomized operations, plus global/screen independent removal, status coalescence and overflow. Actual custom owner: 264 checks / 13 scenario stages (6 generated loads, 3 shows, 28 global and 22 screen callbacks; lifecycle, native/C++ entry, asleep selection, rapid serialized fades, shared timers, callback consumption/removal, callback budget, exact shutdown recovery). Default owner: 35 checks / 4 stages (5 s sleep, BOOT wake and USB hold/disconnect). Stalled initial fade: 15 checks, fault/timeout, no show. CMake stub built 14 source entries and verified only generated ui.c receives rename, obsolete hooks excluded. Checked LVGL v9.5.0 upstream screen loading/completion and animation source contracts. Queue host size 2,552 B vs 2,472 B baseline; three-slot screen registry host size 144 B; timer pool unchanged 784 B. No native build, real animation, physical resource/current measurements or target acceptance claimed. No test harnesses included in production overlay. See [Screens](../watch_ui/Screens.md) and [living specification](../WATCH_UI_STAGE8.md).

### Stage 8.5 input and gestures

Baseline `c0c1ae1`, user approved I-B/W-B/T-B. Strict C++17 syntax compilation of ten real active translation units with interface mocks passed. UBSan model checks 92,380 including 20,000 randomized BOOT holds; default actual owner-loop mock fixture 295 checks; custom fixture 1,263 checks, maximum combined 16 event callbacks per owner pass under burst. Covered both wake-contact policies, early global/screen capture, late swipe cancel, screen transitions, touch/button gates, gesture timing, BOOT classification, wrist/step independence, overflow and shutdown recovery. Mock LVGL clicks/animations and mock hardware are not native validation. Native ESP-IDF build, physical gesture/wrist behavior, RAM/stack and current consumption remain pending. Stage 8.4 native startup/USB wake and measured RAM recorded in [living specification](../WATCH_UI_STAGE8.md). No production tests or test modes.

### Stage 8.5 wrist startup correction

8.5 native startup verified from user's 13:39:01 ESP-IDF 6.1.1 build. RAM after BLE 194435 B (-416 B vs 8.4). Reversed gesture corrected by identity mapping; automatic explicit refresh triggered first observed wrist record 30 ms later and user reported battery wake, whereas diagnostics alone did not restore wake. Approved supplemental driver overlay primes after enable. Actual changed driver compiled under strict C++17 with UBSan and external Bosch/ESP/GPIO mocks; 37,095 assertions (including repeated idle/timeout passes) passed. Covers identity remaps, startup service without GPIO/explicit request, masking/rearm, retry/timeout, no idle polling, step independence, raw acquisition, disable/re-enable, shared refresh token, fault and power-down/restart. Native correction build and fresh-boot battery wake pending. See [living specification](../WATCH_UI_STAGE8.md) for exact evidence and limits.

### Stage 8.5 FIFO interrupt correction and cleanup

User reported failure of immediate startup FIFO service and success with non-wake FIFO interrupts enabled, identity matrix and earlier startup workaround still present. Cleanup restores published normal ready-loop behavior while retaining the two successful configuration changes. Native cleanup build, fresh-boot wrist wake without prime, step counting, other axis accuracy and power measurements pending. Earlier prime-specific host results remain historical, not regression evidence for this cleanup.

Exact normalized comparison against published driver blob `3c118b4c049f745b56c5c8dd81b5b5eecb45d123` passed: only interrupt mask/comment, orientation/comment and ready log differ. Extracted actual `ready_pass()` compiled with GCC C++17 strict warnings and UBSan using mocked helper interfaces; 12 scenarios passed, including 1,000 idle iterations, IRQ/level service, rearm, asserted-pin handling, explicit refresh and timeout, steps-only, power-down, raw pending and helper failures. This is a focused host control-flow test, not a full driver or ESP-IDF build or physical IRQ test.

### Stage 8.6 native acceptance and publication

User log: 2026-12-04 18:03:53, ESP-IDF 6.1.1, `d7adbf3-dirty`, ELF `1d94d8af8`; display awake 2675 ms, MeshCore ready 4035 ms, BHI ready 8325 ms with both FIFO IRQs and IDs 67/52. 288 contacts/2 channels. After BLE internal free 194887 B, largest 122880 B, PSRAM 7676232 B. User confirmed ordinary functionality; published `4344224`. Earlier physical wrist wake confirmation remains valid evidence for tested hardware, not a proof of all IMU features.

### Stage 8.7 framework closeout

See [regression and cleanup](../watch_ui/Regression.md) and [living specification](../WATCH_UI_STAGE8.md). Actual owner and model host regression after local candidate removal of the comment-only source: 8,207 model assertions; 274 default-owner assertions/31 wait checkpoints; 150 independent-owner assertions/13 checkpoints; strict C++17/UBSan passed. Mocked hardware/RTOS/LVGL, no native ESP-IDF toolchain here. No new runtime behavior, release or GitHub publication by assistant. Native cleanup rebuild and user publication pending; Stage 8.8 reference application follows, then Stage 9 measurement.


## Stage 10.7 final regression (7 December 2026)

**Baseline:** `78129ddf770861697f8d8234c309270e7ace37af`; pinned MeshCore `a2921870ce519bc05db29e1a8aa6d717ba19624c`, ESP-IDF 6.1.1, LVGL 9.5.0, companion protocol v14. Host regression and documentation complete; final physical acceptance pending. See [handover section 17](https://github.com/zebbel/meshcoreWatchUltraV2/blob/78129ddf770861697f8d8234c309270e7ace37af/MESHCORE_V1_19_UPDATE_HANDOVER.md#17-stage-107-final-regression-and-documentation--2026-12-07). No production source changed. Five fresh host suites passed 191,702 assertions under ASan/UBSan; 13 mock CMake registration checks passed. Full native build not run here. The published tree omitted the host test files, as requested by the user. Prior host results are historical only; no host test files or simulations are to be delivered or run in future development.

### Final practical target gate

Run `git ls-files --stage -- third_party/MeshCore` and `git -C third_party/MeshCore rev-parse HEAD`; both must report the pinned commit (index mode 160000). Check for unexpected local changes before building. The 10.7 documentation was published at `e98a667`; for final target verification, run `idf.py build`, then `idf.py flash monitor` for a fresh target test if needed. No NVS erase, SD formatting, fullclean or dependency update required. Record each row Passed / Failed / Not run / Deferred, with evidence. Restore user settings after any temporary changes. All rows below start Not run **for this final pass**, even where earlier evidence exists.

| ID | Practical test | Previous evidence | Final pass |
|---|---|---|---|
| R01 | Native build and normal startup; pinned dependency, no unexpected CMake/config changes | 10.5a build/startup passed | Not run |
| R02 | Existing identity, contact/channel counts, settings and bond preserved | 10.5a contacts/channels and bond passed | Not run |
| R03 | Android BLE connect, contact list, disconnect/reconnect without new pairing | 10.1 / 10.5a passed | Not run |
| R04 | Private messages TX/RX and ACK/delivery status | 10.1/10.2/10.5a ordinary messaging passed | Not run |
| R05 | Channel messages TX/RX; German text and emoji | Earlier messaging passed; explicit multilingual edge evidence limited | Not run |
| R06 | `ver`, `board`, `get name`, `gps`, `gps fix` return sensible replies | 10.4a cleanup passed | Not run |
| R07 | Current timezone and BLE name readback/persistence; watch clock unaffected | 10.5a persistence passed | Not run |
| R08 | Software reboot with USB and battery; BLE reconnect | 10.5a five USB + five battery passed | Not run |
| R09 | Display sleep/wake, wrist, touch and buttons | 9.6 accepted; 10.5a display passed | Not run |
| R10 | Normal messaging while on battery, display asleep/wake | Earlier ordinary regression passed | Not run |
| R11 | USB plug/unplug and standalone charger detection | 10.5a passed | Not run |
| R12 | Normal battery-only graceful shutdown; shutdown veto on USB | 10.5a passed | Not run |
| R13 | No retired `PowerDiag` or `CliDiag` reports; ordinary logs retained | 9.6 accepted and 10.4a cleanup passed | Not run |

### Specialized acceptance / explicit deferral register

Use a suitable controlled test setup; never risk existing identity, contacts, bonding or power safety just to exercise a destructive or fault case. An unavailable setup is a reason to record Not run or request a deferral, not a pass. Physical GPS time sync may change the clock; verify correct UTC first and restore settings after testing.

| ID | Outstanding case | Status |
|---|---|---|
| S01 | Full 510-contact dataset and phone list sync (use test data/backups) | Not separately verified on hardware |
| S02 | Peer hash collisions, empty slots, transient anonymous response authorization; direct/flood ACK retry | Historical focused host/ordinary tests; special physical cases not separately established |
| S03 | Malformed UTF-8/padding, short and maximum CLI frames on actual transport | Historical host and general target acceptance; special target evidence incomplete |
| S04 | Valid CRC reception, invalid CRC and CRC-absent RF rejection using appropriate test sender | Ordinary RF accepted; negative cases host-only |
| S05 | Existing phone GPS custom-variable settings | Not run |
| S06 | `gps once` while configured GPS disabled | Not run |
| S07 | Physical GPS fix and release after one-shot | Not run |
| S08 | `gps period 5m` and readback | Not run |
| S09 | `gps period 0` / `gps off` and restore previous mode | Not run |
| S10 | Invalid GPS intervals rejected | Not run on target |
| S11 | `gps sync` with valid GNSS UTC | Not run |
| S12 | Combined `gps once -s` | Not run |
| S13 | Legacy integer timezone migration, signed fractional setters and invalid offsets | Host verified; physical persistence confirmed, detailed cases not separately reported |
| S14 | Live BLE-name save without disconnect, reset to generated default after reboot, reconnect with existing bond; remote mutation rejected | Host verified; custom name/persistence confirmed, remaining detailed cases not separately reported |
| S15 | Compatible client/repeater subscribe, update, unsubscribe, expiry, scoped/direct RF, BLE reconnect | Host verified; physical interoperability not run |
| S16 | Electrical I2C fault injection and exhausted recovery behavior | Simulated only; no intentional fault injection on user's watch required |

Full optional GPS_GUARD policy was not enabled (outside selected implementation); independent electrical power measurements previously declined. These are not new mandatory feature implementations. Older firmware cannot read v2 device preferences after save; do not downgrade blindly. The original PMU I2C electrical cause remains unknown, despite ten successful reboot tests. Complete final practical tests and explicitly agree disposition of specialized untested cases before closing Stage 10. No release or GitHub publication by assistant.

## Stage 11

See [Stage11Cleanup](Stage11Cleanup.md) for the one-pass source cleanup and current native acceptance gate. No host testing performed or required. Previous unresolved target checks remain unresolved until actual evidence or explicit deferral.
