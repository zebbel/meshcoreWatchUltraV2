# MeshCore 4.6.7 — Refactoring implementation plan

**Status:** Approved extensive restructuring (1:B, 2:A, 3:A, 4:A); detailed extraction plan prepared in 4.6.7a, not yet implemented.  
**Baseline:** 4.6.6f hardware-verified candidate; see `MeshCoreArchitectureAudit.md` and `MeshCoreAuditInventory.md`.

## 1. Design invariants

Keep the original five-layer graph and component ownership. Split source files within their existing components before considering new components; use private internal headers rather than broadening public include directories. Preserve the single authoritative native BaseChatMesh contact/channel dataset, one MeshCore owner, original PSRAM allocation strategy, exact capacities and stacks, command and packet budgets, IRQ/event-driven waits, protocol and storage contracts, security restrictions, and pinned dependencies. No extra permanent tasks, polling, second database, SD formatting, SDK changes, NVS migration, user-facing feature changes, or releases. No GitHub writes. No source relocation of pinned upstream code.

Behavioral fixes must be identifiable separately from mechanical extraction. New files should contain complete implementations, not patches or duplicate copies of symbols. Keep CMake explicit source lists. Do not retain a second implementation in a renamed file that might be compiled later. Temporary host stubs/harnesses are not production artifacts. Verification remains alternate app_main, never a hardware-component dependency on upper layers.

## 2. 4.6.7b — Component restructuring

These are proposed target filenames within the existing components, not yet-created files. Adjust names as needed during implementation while keeping the responsibilities and dependencies. Prefer direct C++ methods over PIMPL, dynamic polymorphism or heap allocation. Keep class layout unchanged during purely mechanical splits where possible. Do not increase static/PSRAM allocations by accidentally instantiating duplicate state in multiple translation units.

### B1 — Storage codecs and shared validation

| Current | Proposed responsibility boundary |
|---|---|
| `MeshCoreStorage.cpp` anonymous `File`, LE helpers, read/write contact | `StorageCodec.h/.cpp` (private): bounded exact record serialization, file reader/writer adapter, no SD request logic |
| `Store::load_settings`, save_settings, load/save_contacts, load/save_channels | `StorageRecords.cpp`: dataset serializers, normalize and validate complete records, preserve existing versioned byte layout |
| `Store::load`, service, flush, request/release, update_space | `MeshCoreStorage.cpp`: SD ownership, scheduling, dirty flags, error/cleanup status, orchestration only |
| `reset_sd`, check_reset_sd, reset_owned_sd | `StorageReset.cpp`: exact owned-file paths, SD serial verification and idempotent deletion; boot recovery orchestrated above |
| `Store::valid_settings`, contact/channel validation and equality | `StorageValidation.cpp` or private helper header: one target policy reused by all entry points; use shared radio configuration comparison |
| `IdentityStore.cpp`, `DevicePreferences.cpp`, `ResetJournal.cpp` | Preserve separate NVS responsibilities and schemas; centralize common secure temporary buffer and commit/error idioms only if it reduces duplication |

A03 requires a deliberate tested policy correction, not merely extraction. Maintain ordinary serialized format v3 and support v1/v2 readers. Do not silently clamp or erase a legacy persisted setting. A10 should distinguish successful data load from failed release. A13 remains deferred; no atomic file replacement implementation. Keep `/sdcard/meshCore` paths and 30-minute schedule. Byte-for-byte codec golden tests for all three settings versions, exact contacts/channel records, scope and empty slots; corrupt/truncated/duplicate fixtures and SD mock error injection; no writes to the actual card.

### B2 — Native engine and repositories

Keep `NativeEngine` public facade and one in-place Chat, pool, tracker, repository state and upstream binding. Split method definitions into same-component translation units. Move only genuinely shared constants and helper declarations to private `EngineInternal.h`; internal anonymous helper definitions must not produce ODR conflicts or duplicate state.

| Proposed file | Responsibility / existing symbols |
|---|---|
| `MeshCoreEngine.cpp` | Constructor/destructor, prepare, activate/reset, service/deadline, status and invariant orchestration |
| `EngineReceive.cpp` | RadioView receive envelope, Chat::onRecvPacket, peer lookup/cache, decrypted path checks, per-packet signal metadata, telemetry receive authorization, no forwarding |
| `EngineDataset.cpp` | contact_count/read/write/erase; channel read/write; advert cache, signed advert import/export and discovery callbacks |
| `EngineMessaging.cpp` | private/channel/CLI send, inbound message callbacks, ACK and terminal tracking, repository insertion and expiry, read-state events |
| `EngineSync.cpp` | stable ID selection/completion; revision-based resolver cache; chronological text/binary/CLI merge |
| `EngineAdvanced.cpp` | advanced command parser routing; pending tag/full key/session checks; connections, keepalives, temporary peers, trace and response matching |
| `EngineData.cpp` | raw/control/binary send and callbacks, best-effort diagnostic push queue, packet/radio statistics |
| `EngineScope.cpp` (if meaningful) | session override and scoped flood selection, HMAC transport code; avoid a separate file for a trivial one-function wrapper |

A07 measure lock durations rather than prematurely changing cryptography or public data consistency. A09 consolidate BinaryRepository and CliRepository only around the common fixed-capacity FIFO mechanics: validation/resolution, ID namespace, chronology anchors and payloads stay distinct; do not merge them into the 1000-record text repository. Tests: existing genuine crypto fixtures, invalid path lengths, reserved peers, metadata, scope vectors, duplicate/ACK behavior, exact frame layouts, pool recovery, equal-timestamp ordering, eviction and timeout. Check `sizeof(Runtime)`, `sizeof(NativeEngine)` on target; no change in capacity or allocation fallback policy.

### B3 — Companion command organization

Keep one `CompanionProtocol` instance and one authenticated transport session state. Maintain `service()` as the sole owner of input, output, timeout and submission accounting. A command-family method prepares a frame or invokes the owner callback, never sends directly to transport. Centralize LE codecs/field validation and stable wire IDs; retain outer `known_command`/`valid_command_length` gate plus content validation. Do not change successful frame bytes during extraction. Keep optional host callbacks and version-dependent response logic explicit.

| Proposed file | Command IDs / responsibilities |
|---|---|
| `CompanionProtocol.cpp` | start/stop/refresh/reset, response submission state machine, high-level dispatch, session cancellation, deadlines |
| `CompanionIdentity.cpp` | 1,22 device/app handshake; 23,24 identity transfer; 33–35 signing; 37 PIN; 19,51 lifecycle; 66 local CLI |
| `CompanionContacts.cpp` | 4 contact stream; 9,13,15,30 CRUD; 16–18 share/export/import; 42 path; discovery pushes |
| `CompanionSettings.cpp` | 5,6 time; 8 name; 11,12,14,21,38,40,41,43 settings; 58–61 policy/capability; 63,64 default scope |
| `CompanionMessaging.cpp` | 2,3 outgoing; 10 message synchronization; 31,32 channels; 7 self advert; confirmation/waiting frame |
| `CompanionAdvanced.cpp` | 25–29,36,39,50,52,54–57,62,65 advanced/data/scope dispatch, advanced/data pushes; 20 battery/storage status |
| `CompanionWire.h` (private) | LE16/32, fixed-width strings, capacity-checked helpers, standard error mapping; reuse existing ProtocolInfo, MessageSyncFrame, CompanionDataFrames |

Each of the 59 IDs must remain assigned exactly once in the command dispatch (delegated commands are still handled by native engine). Case groups may be adjusted to align responsibilities; preserve message sync ID revalidation and queue priority. A01 signing correction is a separate testable change: invalid chunk/overflow cancels and wipes; no prefix signing after error, preserve explicit fresh start. A05 snapshot coherence belongs to Bluetooth transport boundary; no MeshCore policy inside hardware. A08 replace positional `CompanionHost` initialization with named construction (C++17-compatible). A11 scope/key copies and FIFO wipe checks. Add host parser tests for malformed content, large lengths, asynchronous submission failure, all wire families, both app target versions, and unchanged unknown-ID errors.

### B4 — Owner task and lifecycle

The owner currently stores almost all runtime state in an anonymous namespace. Avoid scattering globals across files or making them public. Introduce a private `OwnerRuntime`/`OwnerContext` declaration containing the one runtime aggregate plus explicit state references and named method interfaces; keep instance allocation, stack, startup barrier and task lifetime in the coordinator. All other translation units use this same context, not copies. Consider RAII snapshot guard with explicit publication method; no recursive lock, no lock while waiting for hardware/other tasks. Preserve external `MeshCoreApp.h` compatibility; stage 4.7 handles API expansion.

| Proposed file | Responsibility |
|---|---|
| `MeshCoreTask.cpp` | task init, worker startup, command budget, dispatch ordering, service/deadline/wake loop |
| `MeshCoreOwnerInternal.h` | private ownership declarations, Runtime fields, internal method contracts, lock/guard, no SDK interfaces exposed to public app |
| `MeshCoreCommands.cpp` | queue admission, data/radio/inbox operations, validation, apply/result revisions; no direct access from UI |
| `MeshCoreSnapshots.cpp` | published status, coherent read snapshots, revision checks, ready and inbox event coalescing |
| `MeshCoreCompanionHost.cpp` | named callbacks from authenticated parser to owner; local/remote CLI distinction; no re-entry into owner mailbox |
| `MeshCoreLifecycle.cpp` | freeze, flush, stop, persistent intent, await response terminal state, release BLE, reboot/shutdown or restore; boot reset recovery and preference changes |

A02 lifecycle explicit transitions. Model admission state separately from operation outcome: idle, preparing, frozen, waiting_response, executing, recovering, degraded/fault. Preserve accepted command semantics and bounded response timeout. Do not execute a second lifecycle operation or service a pending TX when frozen. For reversible failures (before durable identity/reset intent), restore resources if possible, publish actual results and allow only safe retries if restoration fails. For ambiguous persistent identity/reset commit, do not resume with potentially mismatched identity; reboot into verified persisted state/recovery or fail closed. Verify SD request count and BLE consumers before real shutdown. Do not reboot as a substitute for shutdown. Separate operation accepted, BLE submitted/abandoned and operation completed/failed. A04 keep bond ownership conservative and validate SDK API lifecycle context; retain journal after failed recovery. A06 event loss semantics must be documented and tested. A07 snapshot hold time instrumentation only in verification where possible. A11 explicit secure queue disposal. No new task.

### B5 — Verification organization (mechanical part)

Move the verification implementation from the 1652-line aggregate file into a private `main/verification/` directory, with `VerificationMain.cpp` and separate subsystem files such as `VerifyAdvert.cpp`, `VerifyMessaging.cpp`, `VerifyInboxSync.cpp`, `VerifyAdvanced.cpp`, `VerifyData.cpp`, `VerifyCli.cpp`, `VerifyLifecycle.cpp`, `VerifyProtocol.cpp`, `VerifyStorage.cpp`, `FixtureSupport.h/.cpp`. Keep only one alternate app_main. Do not compile any of these in `hardware/hardware` or production main. Use explicit lists in `main/CMakeLists.txt`; keep verification-only private dependencies. Retain the same fixture log tags, result counts, isolation guards and task stack. Keep aggregate counts identical until 4.6.7d introduces new assertions; if a corrective test is added, document the count increment and retain all prior cases. Shared fake radio/clock/identity helpers are legitimate extraction, not fake production drivers. Verify ordinary and live-sync flag combinations.

### B acceptance gate

Rebuild after each coherent extraction group and run matching host checks; do not accumulate uncompiled changes across all components. Run C++ syntax/interface checks if actual toolchain unavailable and disclose limitations; user target build is authoritative. Check CMake graph, includes, duplicate definitions, conditional class layout, source-list coverage, file bytes after mechanical move, static assertions, symbols, and unchanged successful wire/disk formats. Run full isolated target suite after complete B. Expected baseline at least 249 checks (account for added specific correction cases). Preserve all capacities and stacks. Review binary/heap/stack measurements; any allocation delta must be explained. Separate defects fixed from files moved. Do not claim production ready yet.

## 3. 4.6.7c — Production consolidation

Set `advertised_protocol=14` unconditionally in the normal implementation. Keep legacy private/channel sync frames when app_target_version <3. Use current own firmware identification, not an upstream version string, with no release bump. Remove the special `MESHCORE_VERIFY_PROTOCOL_V14` conditional and CMake define; remove stale build invocation from current docs, preserve historical evidence. Handle stale ON cache explicitly (clear fullclean/reconfigure or diagnostic). Keep `MESHCORE_HARDWARE_VERIFICATION`, `MESHCORE_VERIFY_LIVE_SYNC`, `MESHCORE_VERIFY_STORAGE_WRITES`, `MESHCORE_VERIFY_BLE_RESTART`, `MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS`. Verification options default OFF except explicitly selected fixture. Keep PUBLIC layout macro on engine live-sync when enabled, and MAX_CONTACTS/MAX_GROUP_CHANNELS upstream layout. Confirm 82-byte query, configured PIN and hash mode, repeat flag 0, independent app-version behavior. No release authorization implied by protocol version change.

## 4. 4.6.7d — Integrated regression matrix

Add `INTEGRATION_TEST` in verification-only build. Run existing subsystem cases, then cross-component cases. Use isolated runtime data, fake radio/SD/NVS/PMU interfaces where destructive behavior is involved; real target cryptography where supported; no destructive test on current card or identity. Target test count will be fixed after implementation, not invented now.

| Scenario | Required evidence |
|---|---|
| Concurrent public reads, owner commands and RX | coherent snapshots/revisions, no out-of-range data or dangling pointers; measure worst lock hold duration |
| Command FIFO full and sustained BLE traffic | bounded rejection, retained work and fairness; no starvation of radio; queue and stack counters |
| Connection generation changes at each response stage | old frames rejected, sync/contacts/signing state safe, no cross-session commit |
| Mixed text/binary/CLI with equal timestamps and slot reuse | chronological eligible delivery, no wrong-ID completion, correct eviction counters |
| Inbound telemetry + denied/authorized CLI | permission check before sampling or mutation; no unauthorized GPS/credential/lifecycle effect |
| Delayed inbound packet + RX/TX overlap | per-packet metadata retained, every pool slot returned, mandatory final CAD maintained |
| Pending ACK/advanced request + due SD write | flush deferred until safe, correct monotonic deadline, no busy polling |
| SD mount/write/release mock errors, different card | dirty state retained, accurate error, no unrelated-file changes; storage redesign remains deferred |
| Lifecycle fault injection | freeze/flush/stop ordering, response terminal boundary, journal persistence, recovery outcomes and no duplicated lifecycle action |
| Signing invalid append, overflow, timeout, transport failure | buffer securely wiped and no signable prefix after aborted session |
| Bond classification and interrupted reset mock | reject unknown/shared bonds and changed SD serial before destructive step; marker retained on failure |
| EventBus saturation/startup races | observable missed event, authoritative state recoverable; no lost readiness due solely to reliance on edge events |
| Repeated command/reconnect/fixture rounds | stable allocation/stack watermarks; no leaked pool entries or retained sensitive data; bounded duration and no extra tasks |

Test both ordinary and opt-in live-sync builds; verify source lists and absence of fixture symbols from ordinary ELF. Host sanitizer tests supplement, not substitute for target integration. Distinguish genuine encrypted fixture packets from physical RF. A phone confirmation of message display/read/save is distinct from BLE notification stack submission.

## 5. 4.6.7e — Final validation and documentation

After B–D gates, provide complete consolidated docs including `ROADMAP.md`, architecture, decisions, build settings, storage, protocol, engine and application-facing ownership. Preserve historical checkpoints and explicitly label superseded statements. Include exact changed-file overlay, manifest and actual regression results. Ordinary build must default v14 and exclude fixtures. No destructive tests; no release/push without user's explicit instruction.

Target procedures after C removes the v14 override (for 4.6.7a/b retain the previously approved `-D MESHCORE_VERIFY_PROTOCOL_V14=ON` for target verification):

```sh
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Then normal build, same persistent data and SDK settings:

```sh
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

After production build: observe NVS identity unchanged, clean existing dataset and contact/channel counts, SD released/powered down, native engine and continuous RX, authenticated smartphone and normal contact/channel initialization, reconnect behavior, no watchdog/errors, memory and stack compared with baseline. Explicitly record which real tests remain deferred: actual physical RF, true private ACK and remote repeater exchanges, persistent writes and power-cut recovery, real factory reset/identity import/bond removal and PMU shutdown, sleep/USB reconnection, GPS activation. Do not describe isolated passes as those real tests. If an issue is found, fix and re-run affected suites before accepting 4.6.7e.

## 6. Roadmap after acceptance

4.7 public application API (coherent snapshots, command submission/completion, event semantics and concurrent consumers), 4.8 headless regression, Stage 5 GPS, Stage 6 power management, Stage 7 LVGL/display/touch, Stage 8 watch UI. Do not pull later stages into this refactor. The extensive restructuring approval applies to current architecture cleanup only; migration of NodeSettings to NVS or transactional storage requires a separate explicit decision.

## Implementation checkpoint — 4.6.7b

Source splits B1–B5 have been implemented in the existing components with explicit source lists. The exact delivered organization and behavior corrections are in `MeshCoreRestructuring.md`. Target acceptance remains pending; 4.6.7c permanent protocol v14, 4.6.7d integrated regression and 4.6.7e documentation/production startup remain future milestones.
