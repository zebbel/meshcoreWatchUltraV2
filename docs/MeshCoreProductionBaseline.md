# 4.6.7e — Consolidated MeshCore baseline and ordinary startup gate

**Status (2026-12-02):** 4.6.7d accepted within the agreed practical scope. 4.6.7e documentation and build-audit source delivered; real ordinary ESP-IDF build, ELF audit and hardware startup pending. No new firmware feature, release version increment, GitHub commit or publication authorized.

Apply this overlay after 4.6.7b (`ea5742feebb79376613d3c534b581971aa8928e9`), 4.6.7c, and all three 4.6.7d source ZIPs in that order. The latest accepted target build used the complete sequence, including opt-in live-sync hooks. Preserve the existing pinned dependencies, sdkconfig, partitions, SD and NVS. A local dirty working tree is expected; the ESP-IDF Git-derived app version is not a release identifier.

## 1. Verified history

The following totals were recalculated from the `FINISHED passed=... failed=...` summaries in the five user-supplied target logs. They include aggregate checks; they are not counts of independent requirements or certification of every possible case. All used ESP-IDF v6.1.1 on the ESP32-S3.

| Stage | ELF SHA256 prefix as logged | Reported checks | Failures | Scope |
|---|---|---:|---:|---|
| 4.6.7b | `a39c3d660...` | 249 | 0 | Restructured native components, v14 opt-in |
| 4.6.7c | `d1cfdf2c9...` | 249 | 0 | Permanent v14 |
| 4.6.7d Part 1 | `03c5463f0...` | 284 | 0 | 35 cross-component checks |
| 4.6.7d Part 2 | `1a4ed725b...` | 301 | 0 | Actual startup EventBus and owner mailbox |
| 4.6.7d Part 3 | `2c7dce32b...` | 307 | 0 | Six timed stability checks and interactive live sync |

Part 3 source was compiled on 2026-12-02 at 14:46:13 (target log). Automatic verification completed at 26997 ms. Reported counts: ADVERT 16, MESSAGE 15, INBOX 15, SYNC 20, ADVANCED 17, SCOPE 10, DATA 38, CLI 28, LOCAL 17, RESET 17, PROTOCOL 20, STORAGE 36, INTEGRATION 35, EVENTBUS 8, LIVE_INTEGRATION 9, STABILITY 6. Host-only storage/lifecycle fault suite previously reported 30/30, with mocked SD/record interfaces; it is not included in 307 and was not rerun in this packaging step.

### Live integration evidence

- EventBus startup queue filled to 64, overflow counted, dispatch budget 16, FIFO recovery and temporary subscription cleanup successful. This is an actual startup queue test, not a concurrent production event-loss simulation.
- Part 3 live owner: 512 attempts, 160 accepted and completed, 352 intentional full-queue rejections, zero unexpected errors, eight rounds in 489581 us; high-water 16, max batch 4. Engine and BLE service called on all 48 owner passes, 32 with backlog. This tests real mailbox admission and service call fairness; BLE RX delta was zero during the burst.
- Stability: six timed bursts, 384 attempts, 120 accepted and completed, 264 intentional full rejections, zero other errors; 143 read-only samples over 12076457 us. Internal free heap start/min/end 200943/200907/200943 bytes; PSRAM 7729940/7729940/7729940 bytes. No observed loss in this short run. BLE RX delta zero and generation unchanged during the timed workload; no RF traffic generated.
- Snapshot sampling 48/48 stable; max sample elapsed 439 us, not mutex hold time. Actual instrumented mutex since startup 5323 acquisitions, max held wall interval 2916 us, max wait 1519 us. Part 2 had 5329 acquisitions, max held 1663 us and max wait 19311 us. Wall-time measurements include scheduling/instrumentation, are not hard latency bounds and do not yet justify a redesign. Consider UI contention again in 4.7/4.8.
- Actual authenticated phone session generation 1, then disconnect generation 2 and authenticated reconnect generation 3. Connected 1 submitted/marked; Offline 2 and Offline 3 retained unsynchronized until reconnect, then submitted/marked. Final observed counts 3 submitted, 3 marked, 0 missing, 0 aborted, 3 retained unread, 0 unsynchronized, no drops. By the end of the supplied log 107 received BLE commands, 328 submitted responses, zero failures. User explicitly confirmed: all three messages appeared once in the app. Final second-disconnect/reconnect/settle `LIVE_SYNC_TEST: FINISHED` line was not present in the supplied log; do not claim it was captured. A normal reconnect is included in the ordinary startup gate instead of asking for another special fixture run. All three messages were generated locally through a test hook, not received over physical LoRa.
- Existing NVS identity unchanged across supplied logs; 108 contacts, two channels, clean SD load and power-down. Continuous RX initialized, but raw physical LoRa reception stayed zero. No write fixture or destructive test executed.

### Memory reference

| Measurement | 4.6.7d Part 2 (live sync OFF) | Part 3 (live sync ON) | Ordinary build expectation |
|---|---:|---:|---|
| MeshCore Runtime PSRAM | 641064 B | 641464 B | 641064 B |
| Native engine size | 633440 B | 633712 B | 633440 B |
| Internal free after BLE request | 226275 B | 225827 B | Record actual; no exact assertion |
| Free PSRAM before temporary fixtures | 7729940 B | 7729940 B | Record actual |
| Owner free stack at end | 12496 B | 12528 B | No fixture workload in ordinary build |
| Main free stack at end | 1488 B | 1568 B | No fixture workload in ordinary build |
| Temporary verification worker free stack | 17636 B | 17636 B | Worker absent |

The 400-byte Runtime and 272-byte engine increases are consistent with live-sync-only layout fields; the engine's PUBLIC macro is required for layout consistency in that test build. Do not copy fixture heap/stack measurements into the ordinary boot results. Free heap depends on allocator and BLE state; no long-term leak proof. Existing log lines provide startup memory but ordinary firmware does not print all verification-only metrics.

## 2. Current architecture and ownership

This section is the current MeshCore-specific supplement to ARCHITECTURE.md, DECISIONS.md, MeshCoreTask.md and the 4.6.7 refactoring plan. Older passages describing 200 contacts/16 channels, v7-only capability, radio-off startup or future protocol work are historical and superseded where they conflict with the current source.

- Main retains the layer-only `core`, `hardware`, `meshcore`, `services`, `watch_ui` initialization and loop. Core owns the startup barrier, typed EventBus and Main Scheduler. Main is sole dispatcher/subscription owner; worker publication is bounded, best-effort, and not ISR-safe. No extra permanent tasks, polling or new task affinity.
- MeshCore task is sole mutable protocol owner, unpinned, 16 KiB internal static stack, priority 5. One explicitly allocated PSRAM Runtime; no fallback to scarce internal RAM. Owner mailbox copies commands by value, capacity 16, max four per pass, queue before notification. A full mailbox reports `ESP_ERR_NO_MEM`; accepted does not mean executed. Owner rechecks deadlines and pending work; services engine and companion between bounded batches. Existing hardware drivers, pinned upstream port and five-layer dependency graph stay intact.
- `MeshCoreEngine` contains one native BaseChatMesh dataset, packet pool, repository and protocol state, split into engine lifecycle, receive, dataset, messaging, sync, scope, advanced and data translation units. No second database or forwarding role. Shared native packet pool capacity 32; contacts 400; stable channel slots 40; advertisement path cache 128; volatile text inbox 1000; binary repository 64; CLI repository 32. Full-key identity, six-byte prefix ambiguity checks, stable ID namespaces and chronology anchors are preserved. No production fixture packet injection.
- `MeshCoreCompanion` owns one authenticated transport/session and command dispatch with identity, contacts, settings, messaging and advanced families. Hardware Bluetooth owns GAP, PIN/authentication and transport; the owner handles protocol callbacks. One response submission state machine; link-generation change cancels unsafe old work. Notification stack submission is not an app save acknowledgement.
- `MeshCoreStorage` owns serialization, validation, SD request/release and dirty deadlines; the engine is the authoritative dataset. `MeshCoreTask.cpp` owns lifetime and worker loop; `MeshCoreCommands.cpp`, `MeshCoreSnapshots.cpp`, `MeshCoreCompanionHost.cpp`, `MeshCoreLifecycle.cpp` operate on the same runtime. No new owner or duplicated state. See MeshCoreRestructuring.md for exact split and corrections.
- `MeshCoreApp.h` is the current task-safe application interface, not the old case-conflicting `meshcore.h`. Getters return bounded independent copies with revisions, no raw mutable pointers or secrets. Contacts are dense by collection revision, channels stable by slot, message pages maximum 16. Stale revisions are rejected; retry/read authoritative state. Events carry IDs/revisions, may be lost/coalesced, and do not replace getters. `State::ready` permits startup/reload; `is_ready()` means dataset loaded and startup attempted, not that RF and BLE both succeeded. Actual per-device status is separate. Stage 4.7 formalizes coherent consumer contracts and command completion.

## 3. Current protocol and persistence contract

- Production advertised protocol **14**, unconditional. DEVICE_QUERY is 82 bytes, configured PIN little-endian, repeat flag 0, current path-hash mode. Native identification remains `native-v2/4.6.7c` (development label, not a release number). All 59 defined IDs retain the validated length gate and per-handler content/permission checks. Independent app-target version controls legacy/modern response layout (legacy sync below 3, newer modern; GPS variable threshold 14). Legacy 80-byte info helper is kept for isolated regression, not used to downgrade normal advertisement. No `MESHCORE_VERIFY_PROTOCOL_V14=ON` in current commands. Companion only, no forwarding/repeater support.
- Retention is 24 hours by default (86400 s); synchronized text records eligible for expiry, unsynchronized retained until eligible or bounded eviction. Read/unread state independent of companion sync. Volatile repositories and their IDs are boot-local; do not promise persistence of messages across reboot. Binary/CLI records are separately bounded. Permissions before telemetry sampling; GPS physical acquisition remains Stage 5.
- Committed device identity in NVS `meshcore/identity`, existing 96-byte serialized record; device preferences and reset intent/bond ownership retain their established separate persistence. Do not erase NVS, replace identity on corrupt reads or record secrets in logs. The SD dataset is `/sdcard/meshCore/settings.bin`, `contacts.bin`, `channels.bin`; settings version 3 with v1/v2 readers, contacts/channels version 1. Invalid old settings are rejected, not silently clamped or rewritten. No NVS settings migration or atomic file redesign. Ordinary direct writes can damage destination files if interrupted. Data is not encrypted by this implementation.
- Independent dirty file bits, first dirty absolute deadline (1800 s default), successful file writes clear only their own bits; failures retain dirty RAM/retry; release errors separate from I/O. Serial check guards accidental card replacement, no live hot replacement. Due writes deferred while unsafe RF/engine activity; no clean-data polling. A missing/unreadable startup SD prevents automatic radio/BLE and dataset edits until explicit initial reload. Existing reset journal is for destructive reset recovery, not transactional ordinary writes.
- Lifecycle preserves freeze/flush/stop preflight, response terminal boundary and reboot/shutdown/recovery distinctions. Signed-data buffer wiped on invalidation/overflow. Actual destructive reset, PMU shutdown, bond deletion and ambiguous persistence recovery are not certified by mock tests.

## 4. Ordinary production build

Use this exact procedure from the ESP-IDF environment at project root, after extracting this ZIP over the accepted source sequence. Keep the active sdkconfig and pinned upstream submodules. Do not erase flash/NVS or use a disposable write dataset for this run.

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 -D CMAKE_EXPORT_COMPILE_COMMANDS=ON reconfigure
idf.py build
python tools/check_production_build.py
idf.py flash monitor
```

Stop if the build or audit fails. `fullclean` clears generated build files, not device NVS/SD. All four verification flags OFF are explicit because CMake cache selections persist. Obsolete v14 flag must be absent or OFF. 1800 is the production interval, not a test option. `CMAKE_EXPORT_COMPILE_COMMANDS` requests build metadata for the audit; it has no firmware runtime effect. If using a nondefault build directory, pass `--build-dir <path>` to the audit. If toolchain `nm` is not discovered from CMake, supply `--nm <path to ESP-IDF toolchain nm>`. No host `nm` substitution is required. Do not treat inability to inspect the ELF as a pass.

The read-only Python audit validates cache selections, required ordinary source entries, absence of fixture source and macro definitions (even `=0` is unsafe with `#ifdef`), and the actual unstripped application ELF with one `app_main` and no known fixture symbols/markers. It cannot prove arbitrary future source contains no test code, nor certify freshness of a stale build; run immediately after the clean build. It never writes to the source or device. A normal build contains no verification runner, synthetic messages, owner/EventBus instrumentation, test PIN display, test polling or live-sync layout additions. Retain the guarded verification source for local regression use; the explicit D034 pre-publication source-hook cleanup review remains required before an authorized upload. No publication is being performed here.

### Acceptance checklist (one ordinary boot)

| Evidence | Expected |
|---|---|
| Production build + audit | Successful build; `PRODUCTION_BUILD_AUDIT: PASS` |
| Boot and foundation | No panic, watchdog, reset loop or terminal driver error; normal five-layer startup |
| Existing identity | `MeshCore: Identity loaded (NVS)`; compare phone-visible public identity if available |
| Existing dataset | `SD dataset loaded: contacts=108 channels=2 dirty=0x00` if unchanged; successful release, unmount and power disabled |
| Native engine | `Native BaseChatMesh ready`, pool=32; Runtime and engine expected 641064 and 633440 bytes |
| Radio and BLE | SX1262 configured, automatic continuous RX startup and Bluetooth request; `Task ready (identity valid, SD loaded=1; LoRa=1 BLE=1)` |
| Ordinary app | Connect in official app, confirm existing contacts/channels load; disconnect/reconnect once and confirm it still works. No synthetic messages should appear. |
| No fixtures | No `*_TEST` fixture summaries, no simulated event messages or temporary identity worker. Normal firmware has no per-connection BLE_TEST diagnostic logs: phone observation supplies the evidence. |

Record the actual production boot log, audit output, and smartphone connection/reconnection confirmation. Production acceptance is pending until those results arrive. No further isolated integration expansion requested. Do not initiate real reset, shutdown or identity import just for this gate.

## 5. Packaging checks performed for 4.6.7e

- Reopened the exact prior source ZIPs and combined their files in order in a temporary directory. Re-read GitHub baseline main, documentation and guarded integration/engine sources. No C++ source, CMake file, storage layout or firmware version changed in this delivery. All four prior milestone documents are complete replacements with a current-status notice; prior detailed content is preserved byte-for-byte following that notice. The new consolidated document and root README provide the current roadmap and supersede stale passages in the original large historical documents without replacing them. The original source tree and previous overlays must remain present.
- Real overlay root/main/EventBus/owner/engine/companion CMake scripts exercised in 16 combinations of the four verification flags with mocked ESP-IDF registration; every permitted/rejected combination behaved as expected. Ordinary source selection has no test definitions; opt-in live-sync engine layout macro remains PUBLIC. This is not actual ESP-IDF dependency expansion/linking.
- New audit script tested on 21 host cases with small real host ELFs and simulated build metadata, including negative cases for stale flags, source selection, macros in response files, fixture symbols and log markers, missing ELF/toolchain. These test the audit logic, not the actual watch binary.
- Actual target compiler and complete local upstream checkout unavailable in packaging runtime. No new target ELF, hardware or earlier host fault-suite results claimed here. The provided audit must run on the user's actual build.

## 6. Deferred coverage (not release certification)

Accepted scope reduction: no more isolated integration test development before 4.7 unless a defect is found. The following remain explicitly open: real sustained concurrent BLE and RF traffic with live event loss, final CAD and RF overlap timing, real private ACK/remote repeater exchanges, due SD writes during live traffic, physical SD write and power-cut durability, prolonged heap/leak soak, full lifecycle recovery under actual driver/PMU/NimBLE failure, actual destructive reset/identity import/bond removal, real battery sleep/residency/USB reconnection, GPS acquisition. Earlier mock and isolated encrypted fixture tests must not be presented as these physical tests. Real headless integration remains Stage 4.8. No storage redesign or settings migration without a separate approved decision.

## 7. Current roadmap

This is the current milestone status supplement to historical ROADMAP.md. Do not treat old unchecked historical items as a new requirement to repeat every fixture before 4.7.

| Stage | Status / next action |
|---|---|
| 4.6.7a | Architecture audit completed |
| 4.6.7b | Restructuring accepted, 249/0 |
| 4.6.7c | Permanent protocol v14 accepted, 249/0 |
| 4.6.7d Parts 1–3 | Accepted practical integration scope, 307/0, phone confirmed three messages exactly once |
| 4.6.7e | Documentation and build audit delivered; ordinary build/startup pending |
| 4.7 | Next after acceptance: coherent public application API, read snapshots/revisions, commands and terminal results, event loss recovery, concurrent consumers |
| 4.8 | Headless application regression against public API and relevant deferred hardware evidence |
| Stage 5 | GPS |
| Stage 6 | Power management |
| Stage 7 | LVGL, display and touch |
| Stage 8 | Watch UI |

No release, GitHub commit, push or publication. Preserve prior source ZIP sequence and the pinned baseline. The delivery manifest lists each complete file in this overlay with SHA-256; it is not a patch or complete standalone repository. 
