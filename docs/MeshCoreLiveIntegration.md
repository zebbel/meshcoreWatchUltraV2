# MeshCore 4.6.7d — Part 2: live owner, EventBus and lock instrumentation

> **Current status — 2026-12-02:** 4.6.7d Part 2 target accepted: 301/0, including EventBus 8/8 and live integration 9/9. See [4.6.7e current production baseline](MeshCoreProductionBaseline.md) for authoritative evidence, outstanding coverage and current build instructions. The original implementation-time text below is retained as historical evidence.


Status: source candidate, target compilation and regression pending. Apply after the complete 4.6.7c and 4.6.7d Part 1 overlays. The GitHub baseline for unchanged files remains `ea5742feebb79376613d3c534b581971aa8928e9`. No repository write, release, SDK/submodule change, production feature or data format change. This increment implements the live scheduling, actual EventBus startup queue and lock-timing portions of the D matrix. Remaining integration and fault coverage is explicitly open.

## Target-accepted baseline

User log `Pasted text(5).txt`, ESP-IDF 6.1.1, ELF `03c5463f0...`, 2026-12-02 14:10:15: 284 reported passes including aggregate checks, no failures; 35 integration, 20 protocol (advertised=14), 36 storage. All 48 public read samples stable; max sample elapsed 398 us (not lock hold). Runtime 641064 B, engine 633440 B, internal free after BLE 226419 B, PSRAM free 7729940 B; worker/Main/identity verification stack remaining 12560/1568/17636 B. 108 contacts, two channels, clean SD dataset; 49 BLE commands/158 submitted responses, zero reported failures. No physical RF RX observed. No separate ordinary target build established.

## Implementation

- `EventBus.cpp` runs an eight-check one-shot test on the actual 64-entry EventBus at `events::init()`, after Scheduler initialization and before the other layers initialize or the startup barrier releases. A private temporary Main subscription is the only consumer of synthetic `MessageInboxChanged` revisions; the probe requires an empty queue and registry, checks rejection before initialization, full-queue overflow, 16-event dispatch budget, reentry and registry mutation rejection, FIFO drainage, callback-published event deferral and post-drain recovery. It removes the subscription and all synthetic entries before normal startup. In the successful path EventBus counters include 67 accepted/dispatched probe events, high-water 64 and one deliberate full rejection. These are intentional diagnostic counts, not lost real events. If startup isolation is absent the probe fails without injecting. If drainage fails, verification-only cleanup removes remaining synthetic entries and subscriptions while the registry is still isolated; the failed probe is not accepted. The result is immutable after startup and read by the verification worker following the normal startup barrier. There is no new event type, layout, production API, subscription or permanent task.
- `MeshCoreTask.cpp` records real mutex acquisitions, maximum wait (before take to after acquisition), and maximum held interval (after take to immediately before release). All counters and the timestamp are protected by the existing state mutex, including the coherent metric getter. Timing includes preemption and instrumentation overhead, and excludes the final mutex release call; the observed maximum is not a hard real-time bound. Counts start at boot. No logging, hardware access or additional lock inside the mutex. It also measures real queue high-water/full rejection, completed command count at the end of owner passes, engine/companion service calls, passes ending with a backlog and the maximum commands per pass. The original four-command budget and scheduler behavior are unchanged. The metrics include ordinary owner work, not only fixture work.
- `VerifyLiveIntegration.cpp` uses the existing temporary verification worker and the public `mark_message_read(UINT64_MAX)` API. First verifies that this boot-local ID does not exist and the mailbox is idle. Eight rounds of 64 attempts (512 total) exercise the real admission and processing path, with each round drained before the next. Successful admissions must complete with `ESP_ERR_NOT_FOUND`; the command modifies operation revision/result and diagnostic counters only, not a stored message, SD, identity, radio configuration or retention. No RF injection or TX is requested. Actual queue saturation and engine/BLE calls between bounded batches are required; if scheduling avoids saturation, the coverage check fails rather than declaring it passed. A 15-second absolute deadline and a tick yield while draining keep the workload finite. Public dataset/inbox bounds are checked during the load. Runtime allocation/pool invariants and mutex measurements are checked; heap and BLE traffic deltas are logged observationally. Do not trigger other public inbox commands during this fixture because it asserts exact accepted/processed/operation-revision deltas. Normal phone connection is fine; actual BLE command traffic and RF are not generated or guaranteed by this probe.
- `EventBusVerification.h` and `OwnerVerification.h` declare only verification result/measurement interfaces. Component CMake defines `MESHCORE_VERIFY_INTEGRATION` privately only when the already existing hardware verification flag is on. Main explicitly adds the EventBus dependency and `VerifyLiveIntegration.cpp` only in the verification source list. The Part 1 suite stays unchanged. `VerifyProtocol.cpp` invokes the new live suite after the successful Part 1 gate. The eight EventBus checks have their own early log; the nine live checks include an aggregate EventBus check and must pass for the existing protocol/storage acceptance gate to succeed. Neither the old 20 protocol nor 36 storage success count is increased. Failure or missing coverage is reported rather than silently skipped.

## Host checks actually run

- Original full `MeshCoreTask.cpp` and `EventBus.cpp` reconstructed from the pinned GitHub commit and verified by Git blob SHA-1 (`dea0eb8bb11edd1f47efc44c0b26bfac739846db` and `98d4610bb1edb7a50bc187799e4a99abcbe43ae6`). The production source with only the new verification conditional removed matches the original source excluding blank lines; no SDK changes or layout macro changes. Main CMake and VerifyProtocol replacements use the exact Part 1 ZIP versions; owner component CMake uses the exact 4.6.7c ZIP version.
- Actual modified `EventBus.cpp` compiled in both ordinary and verification modes with GCC C++17 `-Wall -Wextra -Werror`, ASan and UBSan, using host adapters for FreeRTOS critical sections/task identity, scheduler wake and logging. Startup 8/8; additional normal post-init publication/dispatch and non-owner subscription/dispatch guards passed; ordinary host ELF has no startup probe symbols. This is not a real FreeRTOS target timing or concurrency test.
- Exact extracted `take_state`/`give_state` verification implementations passed 200 acquisitions across two host threads using a mutex and monotonic host clock, under the same compiler warnings and sanitizers. This does not constitute a full target owner compile or locking proof.
- Actual `VerifyLiveIntegration.cpp` compiled and ran with simulated public owner snapshots, admission, completion and service counters. Nominal 9/9; three negative scenarios (missed engine service during backlog, incorrect terminal command result, failed EventBus) each correctly failed the intended assertion. Real owner/SDK linking, scheduling, saturation, elapsed times and command completion remain target checks.
- Mock CMake registration passed nine component/configuration combinations (main, EventBus and owner in ordinary, read-only verification and opt-in live-sync). Existing Part 1 and upstream tests were not rerun here. Full ESP-IDF compiler, complete upstream checkout and real hardware unavailable in this packaging runtime. No ordinary target ELF yet.

## Target verification

Extract the full changed files in this ZIP into the existing project root after Part 1. Preserve sdkconfig, submodules, existing SD and NVS. Do not erase flash or NVS. Keep storage-write and BLE-restart fixtures OFF for this run.

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Expected summaries if all target checks complete:

```
EVENTBUS_TEST: FINISHED passed=8 failed=0 expected=8 (before layer startup)
INTEGRATION_TEST: FINISHED passed=35 failed=0 expected=35 (...)
LIVE_INTEGRATION_TEST: FINISHED passed=9 failed=0 expected=9 (...)
PROTOCOL_TEST: FINISHED passed=20 failed=0 (... advertised=14)
STORAGE_TEST: FINISHED passed=36 failed=0 (...)
```

Total 301 reported passes including aggregate checks (249 baseline + 35 Part 1 + 8 EventBus + 9 live). Report actual admission/overflow counts, engine/companion service deltas and backlog, measured maximum held/wait times, heap, stack, BLE and startup status. A missed-saturation or incomplete workload result is not a pass. If any failure occurs, retain the log and resolve it before moving forward. No destructive tests are requested. Existing normal startup or normal phone activity may still perform ordinary firmware persistence independently of the test.

## Outstanding D matrix

The next increment must still address actual Store mount/write/release mock fault injection and dirty/ACK deadline coexistence, full owner lifecycle/recovery/journal/bond fault injection, real session changes during transport stages, repeated live BLE reconnect/memory stability, opt-in live-sync target run and normal target ELF fixture exclusion. The existing EventBus startup saturation test does not force loss of real readiness or message events under concurrent publishers; live startup races and authoritative recovery after actual concurrent event loss remain open. The live mailbox stress does not prove RF scheduling fairness under sustained physical RX/TX or sustained BLE requests; it proves only the measured owner service calls under a controlled mailbox load. Combined live telemetry/CLI authorization, physical RF/final CAD, real reset/SD power-cut/PMU shutdown, sleep and GPS remain separate or deferred. Do not claim that Part 2 completes the D matrix. No GitHub publication or release increment authorized.
