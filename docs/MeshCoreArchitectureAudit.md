# MeshCore 4.6.7a — Architecture and source audit

**Status:** Audit checkpoint complete for the available reconstructed baseline; corrective work and native integration regression pending.  
**Date:** 2026-12-02  
**Baseline:** Hardware-verified 4.6.6f verification candidate (ESP-IDF 6.1.1, ELF `f5b5344d3...`).  
**Approved decisions:** 1:B extensive restructuring; 2:A preserve capacities and stack sizes; 3:A defer transactional SD redesign; 4:A read-only target regression followed by ordinary production startup.

## 1. Scope and provenance

Reconstructed the latest changed-file tree by applying these existing full-file overlays in chronological order: `4.6.2_cleanup`, `4.6.3_cleanup`, `4.6.4_cleanup`, `4.6.5_cleanup`, `4.6.6_source_overlay`, `4.6.6_Fix1`, `4.6.6_scope_v14_inventory`, `4.6.6c_source_overlay`, `4.6.6c_Fix1`, `4.6.6d_source_overlay`, `4.6.6e_part1_source_overlay`, `4.6.6e_part2_source_overlay`, `4.6.6f_v14_verification_source_overlay`. All are `meshcoreWatchUltraV2_*.zip` artifacts. All 13 ZIP CRC checks passed. The final 85 effective files match the last contributing ZIP byte for byte; 63 are C++ sources/headers. See `MeshCoreAuditInventory.md` for exact SHA-256 values. The published baseline is `zebbel/meshcoreWatchUltraV2` commit `50963dac381bb93cbdec5b6accc2f5e778a44b00` (4.6.5). Read its tree, root and unchanged component CMake files, command FIFO, and service platform bridge through GitHub (read only). Pinned upstream MeshCore `75b04ef06def54b348400cb1b138afb6749ffd4f`; do not update it or Monocypher in this refactor.

The reconstructed overlay is not a full checkout, and no assertion is made that the user's local working directory is byte-identical to it. This audit covers the current local MeshCore implementation, changed hardware/build paths, and declared dependency graph using the inspected unchanged build metadata. It is not a complete ESP-IDF, upstream, SDK, hardware-driver, or concurrency proof. No source/build files changed in 4.6.7a. No GitHub writes, SDK configuration changes, version bump, flash or destructive storage action.

## 2. Current architecture

| Layer | Components and responsibilities |
|---|---|
| Core | EventBus, Scheduler, Startup and core coordinator; no dependency on higher layers |
| Hardware | board, System, NVS, SD, SX1262, Bluetooth, AXP2101, XL9555, PCF85063A, MIA_M10Q, MCUTemperature, hardware coordinator |
| MeshCore | MeshCorePort (upstream and adapters); MeshCoreStorage (records, persistence, lifecycle helper); MeshCoreEngine (native engine and repositories); MeshCoreCompanion (BLE framing and sessions); meshcore (owner task and application facade) |
| Services | TimeService and services coordinator; CompanionPlatformBridge injects function pointers before Startup release, no upward MeshCore link |
| Watch UI | watch_ui coordinator, no active display integration yet |
| Composition root | main; selects ordinary app_main or the isolated verification entry point |

Declared application dependencies (direct local edges only, SDK and third-party internals excluded; main shown with union of normal and verification dependencies):

```text
EventBus -> Scheduler
Scheduler, Startup -> none
core -> EventBus, Scheduler, Startup
AXP2101 -> EventBus, NVS, Scheduler, board
Bluetooth -> NVS
MCUTemperature, NVS, System, board -> none
MIA_M10Q -> AXP2101, Scheduler, Startup, board
PCF85063A, XL9555 -> board
SD, SX1262 -> AXP2101, XL9555, board
hardware -> AXP2101, NVS, Startup, System, XL9555, board
MeshCorePort -> SX1262
MeshCoreStorage -> MeshCorePort, NVS, SD
MeshCoreEngine -> MeshCorePort, MeshCoreStorage
MeshCoreCompanion -> Bluetooth, MeshCorePort, MeshCoreStorage
meshcore -> AXP2101, Bluetooth, EventBus, MeshCoreCompanion,
            MeshCoreEngine, MeshCorePort, MeshCoreStorage, SD, Scheduler, Startup
TimeService -> MIA_M10Q, PCF85063A, Scheduler, Startup
services -> AXP2101, MCUTemperature, MIA_M10Q, Scheduler, TimeService, meshcore
watch_ui -> none
main -> AXP2101, Bluetooth, MeshCoreStorage, Scheduler, core, hardware,
        meshcore, services, watch_ui
```

A depth-first topological check of the inspected CMake declarations passed (25 nodes, 65 edges including verification dependencies, no local cycles or upward layer edges). This is a declared graph check, not an actual CMake/SDK dependency expansion or linker test. Maintain public layout macros `MAX_CONTACTS=400`, `MAX_GROUP_CHANNELS=40` on MeshCorePort and the public `MESHCORE_VERIFY_LIVE_SYNC` layout guard on MeshCoreEngine. Keep `main` as the composition root. Do not move `HardwareVerification.cpp` into the hardware component's compiled SRCS: it depends on upper layers and is an alternate app entry point. The current component registration selects it from main only.

## 3. Source inventory and refactoring pressure

| File (current overlay) | Lines | Observed responsibilities |
|---|---:|---|
| `hardware/hardware/HardwareVerification.cpp` | 1652 | Test orchestration, real target checks, isolated upstream fake-radio engines, every subsystem fixture, optional live sync |
| `meshcore/MeshCoreEngine/MeshCoreEngine.cpp` | 1051 | Native adapter, RX validation, Chat callbacks, contact/channel database, inbox and ACKs, scopes, advanced/anonymous transactions, telemetry, data and scheduling |
| `meshcore/meshcore/MeshCoreTask.cpp` | 763 | Global state, runtime, task and mailbox, snapshots, owner service callbacks, startup, data mutations, lifecycle, persistence scheduling, event publication |
| `meshcore/MeshCoreCompanion/CompanionProtocol.cpp` | 558 | Authentication/session state, parser and command dispatch, serialization, contacts stream, async responses, message sync, signing, time requests |
| `meshcore/MeshCoreStorage/MeshCoreStorage.cpp` | 464 | File I/O, record codecs, validation, dataset adapter, card ownership, batch save, reset path |
| `meshcore/MeshCoreEngine/include/MeshCoreEngine.h` | 266 | Engine public facade plus private Chat, storage, tracker, pool, callback implementation details |
| `meshcore/MeshCoreEngine/include/MessageInbox.h` | 198 | Intrusive global/conversation ordering, expiry, summaries, notification, read/sync states |
| `hardware/Bluetooth/BondOwnership.cpp` | 127 | Persistent exclusive scope and peer ledger, live classification, boot recovery deletions |

The five largest translation units total 4,488 lines. Size alone is not a defect. The strongest reasons to split are independently testable responsibilities, explicit ownership boundaries, duplicated parsing and lifecycle recovery decisions. See `MeshCoreRefactoringPlan.md` for the staged extraction map. Avoid duplicating native contact/channel datasets or creating a task per subsystem.

## 4. Ownership and synchronization audit

| State/resource | Current owner / boundary | Preserve or improve |
|---|---|---|
| Native engine/Dispatcher, contact and channel database | MeshCore owner; public readers copy under snapshot mutex | One authoritative dataset. Separate owner-only methods from public copy methods; no borrowed pointers across tasks |
| Runtime and repositories | Single PSRAM allocation; owner writes; protected public inbox reads | Same capacities, no heap allocation on insertion, stable IDs; no duplicate repository |
| Application commands | 16 value-copy FIFO under snapshot lock; owner pops 4 per service pass | Explicit admission freeze; clear sensitive copies; queue acceptance != execution |
| Radio/SX1262 | Owner only; IRQ wakes task; Dispatcher owns in-flight packet | Preserve 32 packet slots, final CAD, delayed RX signal metadata and no forwarding |
| SD | Store request/session/release; owner waits for safe packet/ACK/advanced state | No I/O under snapshot mutex; existing dirty-bit scheduling and card-serial checks |
| Bluetooth | Hardware lifecycle guard, TX guard, data guard; NimBLE host callbacks | Generation-checked frames and submission counters; no host API while data guard held; retain wipes |
| Clock and platform | Services injected callbacks; ticketed Main time request | Keep service callback outside state lock if it may perform hardware access |
| EventBus | Main dispatch; owner publishes copied IDs/revisions outside snapshot lock | Best-effort notification, snapshots authoritative |
| Lifecycle | Owner preflight freezes command admission, flushes, stops radio; response boundary then release/reboot/off | Make explicit state machine and report recovery result, no duplicate execution |

Inspected owner code `MeshCoreTask.cpp:113–134,246–278,315–404,512–648,703–739`; session code `CompanionProtocol.cpp:49–83,435–557`; engine code `MeshCoreEngine.cpp:278–350,434–445,456–495,534–550,1020–1033`. Positive findings: storage and radio reconfiguration run outside the snapshot lock; session reset wipes input/output/signing; synchronization commits a stable ID on successful submission in the same generation; event publication is outside the state mutex; IRQ/pending work uses a bounded wait rather than an unconditional periodic task. Incoming telemetry uses a permission check before hardware sampling outside the dataset lock. No violation of the five-layer declared graph found. Lock-duration, multi-core interleavings, actual SDK callback behavior, and owner latency remain unmeasured.

## 5. Findings and required disposition

Priority P1 = resolve before normal production v14 acceptance; P2 = address in restructuring/integration or explicitly document validated disposition; Deferred = already agreed scope boundary. Evidence distinguishes reproduced behavior from static source observations and unverified risks. Do not apply a behavioral change by merely moving files; isolate corrections and give each its own test.

| ID | Priority | Evidence and consequence | Required correction / acceptance |
|---|---|---|---|
| A01 | P1 | `SigningSession.h:26–34`: append returns `full`/`invalid` without clearing; parser `CompanionProtocol.cpp:170,403–407` returns an error but does not cancel. A host probe reproduced signing of a one-byte prefix after rejecting an oversized append. Violates the approved clear-on-error signing policy; a client ignoring the error may sign unintended partial data. | Abort and securely clear signing on relevant malformed/overflow/failed append; finish after error returns bad state. Test fresh start, allocation failure, session replacement, zero-length/malformed chunk, overflow, and exact 8192-byte success. Do not change successful frame layouts. |
| A02 | P1 | `MeshCoreTask.cpp:338–340,352,393,601–607`: recovery calls radio.start and sometimes activate_companion but discards result. `LifecyclePreparation.h:8–14` unfreezes on stop error without an explicit restoration outcome. A failed operation may return to admission with unavailable radio/BLE; public status lacks a coherent recovery outcome. Static finding, no real failure reproduced. | Centralize transitions; publish primary error AND restoration results, only reopen safe operations, leave degraded/fault state visible; do not silently simulate shutdown. Test flush failure, IRQ arriving after flush, partial stop, failed restart, BLE teardown failure and PMU request that returns. |
| A03 | P1 | `MeshCoreStorage.cpp:163–171` (`Store::valid_settings`): repeating not rejected, RX/airtime numeric policy not centralized. Command 11 rejects repeating, device info always reports off (`CompanionProtocol.cpp:285–300`, `ProtocolInfo.h`), public settings assignment can store repeating=true. CLI has narrower RX/AF grammar than command 21. `safe_tuning()` (`MeshCoreEngine.cpp:594–596`) rejects unsafe timeout products only at use. | Shared target settings policy; never enable forwarding; do not silently accept unsupported repeating. Define valid timing ranges using the pinned arithmetic and hardware limits; preserve legitimate legacy values including dutycycle 1–100%. Keep disk format v3; explicitly define how to handle existing unsupported values, never silently erase/rewrite on load. Test public API, CLI, BLE, old file values and rejection without partial radio reconfiguration. |
| A04 | P1 | `BondOwnership.cpp:82–95` checks live bond tables while host active; `:96–125` uses isolated SDK init/deinit and per-peer deletion. `MeshCoreTask.cpp:344–356` journals after preflight. Unknown/shared bonds are rejected; real SDK delete idempotence, store iteration locking and persistence through interruption have not been established by isolated fixtures. | Preserve conservative restriction and boot-time recheck. Review SDK call context with actual ESP-IDF headers, test simulated per-step failures; no blanket bond deletion or real reset. If SDK behavior is uncertain, keep an explicit verification limitation. |
| A05 | P2 | `BleTransportAdapter.cpp:30–40` gets hardware link and per-consumer transport status using two separate calls. A disconnect/reconnect can occur between them; `send_for_session`/`receive_for_session` still recheck generation, so this is a snapshot-coherence risk, not a proven stale-frame leak. | Prefer one atomic transport/link snapshot under hardware data lock, or validate generation on both reads; retain final send/receive guards. Test disconnect during refresh and old generation invalidation. |
| A06 | P2 | `MeshCoreTask.cpp:405–413,437–453`: ready/changed event attempts are not retried on full EventBus; counters or flags expose loss. By design, readers can recover from authoritative snapshots, but the eventual 4.7 UI must not depend solely on notifications. | Specify level-vs-edge events and retry/coalescing policy; no extra idle polling. Preserve bounded received-notice queue and counters. Stress full EventBus and startup barrier; document resnapshot rule. |
| A07 | P2 | `MeshCoreEngine.cpp:278–285,345–350,534–550`: first-use ECDH/cache update and BaseChatMesh contact/text callbacks under state mutex. Fixed-size bounded work, no blocking RF/SD directly here, but cryptography and 1000-record scans can hold the snapshot mutex for nontrivial time. | Measure worst-case hold times (including full inbox/400 contacts and cache misses). Use explicit guards and owner-private work where safe; never weaken consistency or introduce a second database. |
| A08 | P2 | `CompanionProtocol.cpp:166–433` mixes 59 command families with ad-hoc LE helpers, duplicative length checks and positional host callback initialization (`MeshCoreTask.cpp` just before worker loop). Reordering same-signature pointers could compile with wrong handler. `NativeCli.h:48` and `CompanionProtocol.cpp:193` duplicate version strings. | Named host construction, command family extraction, shared bounded codecs and one firmware identification constant. Keep strict optional lengths and error codes; avoid a generic dispatch table that obscures authorization. Retain all 59 IDs. |
| A09 | P2 | `MeshCoreStorage.cpp:40–43` duplicates radio equality with owner at `MeshCoreTask.cpp:210–213`; binary and CLI repositories use near-identical bounded scan/eviction/completion loops (`BinaryRepository.h:9–34`, `CliRepository.h:14–33`). | Consolidate policy-free helpers, preserve binary/CLI namespaces and chronological merge anchors; keep text inbox separate because its read/retention semantics differ. No new heap or virtual dispatch for repository storage. |
| A10 | P2 | `MeshCoreStorage.cpp:202–232,349–388`: load reports I/O status separately from release cleanup. On release failure it can return loaded=true; lifecycle flush checks cleanup and retained request. Ordinary save marks individual files clean and counts batches only when cleanup succeeds. | Make cleanup vs data-load success explicit, test cleanup failure and safe retry, never treat a still-held SD session as safe shutdown. Preserve 30-minute schedule and existing formats. |
| A11 | P2 | Published `CommandQueue.h` pop uses `entries_[head_]=T{}`; owner wipes local `command.data` after dispatch (`MeshCoreTask.cpp:566–567,696–700`). Logical clearing exists; explicit secure wiping of full queue slot/padding and all transient scope/key copies needs review. Bluetooth transport and SigningSession already use explicit wipes. | Use explicit bounded wipe for sensitive discarded slots/copies, then restore valid empty state; test retained bytes, failure/rejection paths, compiler optimization, no secrets in logs. SDK/crypto stack copies and flash wear leveling mean this is not a claim of forensic erasure. |
| A12 | P2 | `MeshCoreCompanion/CMakeLists.txt`, `ProtocolInfo.h`: special v14 flag still controls version. `main/CMakeLists.txt` selects fixture outside hardware component; live sync changes engine layout via PUBLIC macro. | In 4.6.7c set protocol 14 permanently, keep app version separate; remove special override and fail or clearly warn on stale CMake cache; maintain build layout guards and independent production entry point. Test normal and fixture source lists and absence of verification symbols in normal ELF. |
| A13 | Deferred | `MeshCoreStorage.cpp:File` opens ordinary save with `wb`; `save_contacts` opens before checking every record; direct truncation and per-file fsync, not atomic replacement. A power cut or write failure can leave a corrupt file; three files are not a transaction. Loader rejects corrupt file rather than replacing it with defaults. | Per approval, document and defer transactional redesign. Add in-memory/file fault fixtures only; preserve storage formats and locations. Do not change to NVS without separate migration decision. |
| A14 | P2 | `NativeEngine::next_companion_message` rebuilds contact/channel resolution index on revision change, caches text candidate and merges binary/CLI each call; `CompanionProtocol::send_output` revalidates before send, commit after stack submission. Good ownership, but sustained RX + BLE commands can starve best-effort pushes because normal commands/streams take precedence. | Test bounded queue/drop counters and fairness under mixed load. Do not claim exactly-once phone receipt or durable phone storage. Keep priority and semantics unless regression proves a fix necessary. |

Line numbers refer to the reconstructed 4.6.6f overlay; use named functions if source moves. A01 is reproduced; A02/A03/A06/A08/A09/A10/A12/A13 are direct static observations; other risks need focused verification. No confirmed exploitable race or hardware failure is asserted. Audit severity and extraction sequence are implementation decisions, not newly approved functional scope.

## 6. Storage contract — unchanged

| Owner | Location / format | Notes |
|---|---|---|
| NodeSettings and default scope | `/sdcard/meshCore/settings.bin` v3, 119 B; reader supports v1 (45 B) and v2 (115 B) | Dirty at mutation, batched 1800 s default; controlled lifecycle flush |
| Contacts | `/sdcard/meshCore/contacts.bin` v1, 3 B header + 151 B per record | 400 persistent slots, excludes reserved anonymous peers |
| Channels | `/sdcard/meshCore/channels.bin` v1, 2 B header, 1 B per slot plus 65 B per occupied slot | 40 slots, persistent key material; keep slot identity |
| Identity | NVS `meshcore/identity`, 96 B | 64 private + 32 public; validated/derived and committed before activation |
| Local preferences | NVS `meshcore/deviceprefs`, 6 B | version, LE32 PIN, signed UTC offset |
| Factory reset intent | NVS `meshcore/reset_pending`, 5 B | version and original SD serial; journal recovery prior to runtime activation |
| BLE ownership | NVS `bleownership/scope`, `bleownership/peers` | scope string and 226 B peer ledger, SDK owns actual bond keys |
| Message/diagnostic/route state | PSRAM/RAM | Volatile; no new SD history |

Normal load requires SD before starting native radio and BLE. Settings do not currently load independently from SD. The previous discussion of moving 119 B of settings into NVS was a proposal only. No migration, encryption configuration, ordinary transactional rewrite, unrelated-file deletion, or change in write cadence is authorized here. A clean existing dataset makes the supplied read-only fixture safe; disabling `MESHCORE_VERIFY_STORAGE_WRITES` disables intentional write fixtures, not every ordinary firmware persistence operation. Missing owned files may be marked dirty and normal Bluetooth ownership tracking can persist metadata.

## 7. Measured baseline and constraints

From `Pasted text(20261202-095949).txt`, lines 58, 89–97, 98–123, 321–341, 379–380: runtime 641,064 bytes (626.04 KiB); native engine 633,440 bytes; internal heap free after BLE request 226,451 B / largest 147,456 B; free PSRAM 7,729,940 B; owner stack free 12,688 B of 16,384; Main free 1,568 B; temporary verification stack free 17,720 B of 24,576. Ready 2161 ms. 108 contacts, 2 channels, clean dataset; 50 commands and 159 submitted responses, zero reported transport failures. Native RF RX counter zero. Baseline total 249 checks, including aggregate checks, not 249 independent end-to-end scenarios. This is historical target evidence, not a new run for this checkpoint. No current consumption or sleep residency measurements.

Retain current capacities: contacts 400, channels 40, text 1000, binary 64, CLI 32, packet pool 32, advert path/signed cache 128 each as configured, reserved peers 8, advanced pending 1, remote connections 16, command FIFO 16, signing buffer 8192 B temporary; no permanent task or stack reductions. Keep idle wake semantics, mandatory final CAD, no repeating, privacy rules, anonymous-slot cleanup, exact frame layouts, version negotiation and bounded response deadlines.

## 8. Audit verification performed now

- 13 input ZIP CRC checks and 85 effective reconstructed file hash comparisons passed.
- Static declared local CMake graph: 25 nodes and 65 edges including verification dependencies, no cycles/upward layer edges.
- Recounted all 12 target suite completion lines from the supplied 4.6.6f log: 249 passed, zero failed, with aggregate general suite.
- GCC C++17 `-Wall -Wextra -Werror -fsanitize=address,undefined` host probe against the actual SigningSession header: confirmed A01 behavior and verified 8192-byte wipe on finish. No sanitizer errors in that probe. This is evidence of a behavior requiring correction, not a passing conformance test for overflow cleanup. The probe allocated a mock signing buffer and used a callback that records message length; no real key or actual NVS involved.
- No new native build, full host regression or target fixture run: `idf.py` not installed in the packaging runtime; unchanged baseline sources were not rebuilt. No new regression result claimed for 4.6.7a. User need not reflash a documentation-only checkpoint.

## 9. Next checkpoint

4.6.7b implements the approved extensive restructuring using the responsibility map and acceptance gates in `MeshCoreRefactoringPlan.md`. Resolve A01/A02/A03 and assess A04 before promotion to production; prioritize separable corrections, then mechanical file moves, then verify. 4.6.7c makes v14 permanent; 4.6.7d integrated regression; 4.6.7e final documentation and normal target startup. 4.7 public application API follows. Physical RF interoperability, actual SD durability/recovery, identity replacement, live PMU shutdown and GPS remain separate outstanding verification items. Only the user updates GitHub.

## 4.6.7b disposition

The findings above are historical baseline observations. A01/A02/A03/A05/A08/A09/A10/A11 have source corrections in the candidate; see `MeshCoreRestructuring.md` for details and verification boundaries. A04/A06/A07/A12/A13/A14 remain explicitly open/deferred. Actual target compilation and regression are pending.
