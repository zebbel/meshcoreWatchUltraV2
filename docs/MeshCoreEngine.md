# MeshCore native chat integration — 4.6.3 checkpoint

**Current 4.6.5 checkpoint:** The published 4.6.4 repository now feeds the official smartphone message synchronization protocol using a stable ID, revision-cached eligibility and channel slot remapping. The native engine remains the sole owner of retained records, and a successful same-session Bluetooth host submission marks the existing record without changing watch read/new status. No extra task, no RF changes, no SD history. Full design and new target verification procedure in [MeshCoreSync.md](MeshCoreSync.md). Production 4.6.4 startup and user publication verified (tree `54ef6e40ada8fd6aa63280508534c6e8303fbad3`); physical SD retention test deferred. Host tests for 4.6.5 passed. Target compilation, all five isolated suites, and the opt-in connected/offline/reconnect Public-channel app test passed. The user confirmed that all three named messages appeared exactly once in the official app. Fixture-free production startup and user GitHub update remain pending; controlled physical RF-to-app and private/signed app synchronization are deferred. See MeshCoreSync.md for evidence and production commands. Earlier sections retain historical evidence and are superseded where they describe missing synchronization, earlier build flags/status or counts.


## Current 4.6.4 development checkpoint

The user published 4.6.3 at tree `362bea06de6755f2f84c8b48f39314a9a5df7b44`. The 4.6.4 overlay extends the existing native messaging repository without altering upstream crypto, RF routing, companion send commands or SDK settings. The 1,000-slot PSRAM repository now has linked global/per-conversation order, compact summaries, independent read/sync/counter state, expiry on cached monotonic deadlines, and revision-checked bounded getters. Owner locking covers all message mutations; receive IDs and coalesced revision events are published outside the lock. The engine includes the earliest eligible retention deadline even when RF is unavailable. Settings v3 persists the retention preference only; no message history or new file on SD. See [MeshCoreInbox.md](MeshCoreInbox.md), [MeshCoreStorage.md](MeshCoreStorage.md) and [EVENTBUS.md](EVENTBUS.md). Host regression and syntax checks passed again at cleanup; ESP-IDF 6.1.1 target build and watchdog-free isolated verification passed (ADVERT 16/16, MESSAGE 15/15, INBOX 15/15, general 28/28). Physical SD retention persistence is deferred by user; fixture-free startup and publication remain pending. Earlier sections are historical and their feature descriptions, memory and fixture counts must not be used as current 4.6.4 expectations.

---

Current status: 4.6.3 messaging and basic volatile inbox are implemented in a development overlay on published main tree `a24fbe8fe85ef71948bc63ed2a532863899a19a0`; fresh host simulated regression passed during cleanup; actual ESP-IDF 6.1.1 target build and hardware fixtures passed (16/16 advertisements, 15/15 messaging, 25/25 enclosing general checks), with live phone transmission/retries, four ACK timeouts and one received message retained. Final fixture-free production startup and user GitHub update remain pending. See [MeshCoreMessaging.md](MeshCoreMessaging.md) for the full current messaging design, implementation limits, protocol commands and build/verification instructions, and [MeshCoreCheckpoint.md](MeshCoreCheckpoint.md) for the cumulative roadmap, decisions and production 4.6.2 evidence. The earlier sections below are retained as historical design and test evidence, not the current protocol whitelist, feature status, build instructions or verification counts. Follow the current production startup gate in MeshCoreMessaging.md. This consolidated source ZIP includes all three complete updated Markdown documents; no separate documentation patch is required. In particular, messaging is now active; the 4.6.2 adverts-only restrictions are superseded. The user has supplied the final production startup and successful SD batch log and published 4.6.2. No GitHub writes or release by the assistant.

4.6.3 cleanup preserves all 13 non-documentation files from the tested overlay byte-for-byte. Runtime PSRAM measured 511,680 B, free PSRAM 7,869,204 B after BLE request, worker stack free 12,656 B in initial verification. Final live counters: five local transmissions completed, four private attempt ACK timeouts, one incoming message retained, three total inbox entries, pool free 32/32, zero ownership errors and zero BLE response failures. Actual remote ACK, received-message subtype, controlled peer delivery and stress/fault/sleep tests remain open. No source changes after target success; host regression rebuilt and passed 1,238 + 54 assertions with simulated interfaces and sanitizers. See MeshCoreMessaging.md for precise evidence and limitations.

---

# MeshCore native chat integration — 4.6.2 advertisements and discovery

Status: 4.6.2 consolidated development checkpoint; actual ESP-IDF 6.1.1 target verification passed (original 23/23, extended 24/24 enclosing fixture and 16/16 isolated signed-advertisement cases), live advertisement reception and local transmission observed. Final fixture-free production regression and user GitHub update pending. Baseline `4aea6e1156267fa502a233563e2b33210f972347` in `zebbel/meshcoreWatchUltraV2`, main. The user verified and published the 4.6.1 production checkpoint (ELF `61ddf03df...`). MeshCore remains pinned at `75b04ef06def54b348400cb1b138afb6749ffd4f`; neither upstream submodule is modified. Only the user updates GitHub. Not a firmware release.

## Approved decisions and implementation

- BaseChatMesh owns the sole runtime contact/channel tables (400 contacts, 40 channels). Storage streams validated records directly into these tables through the owner-only Dataset interface; the separate Store arrays and passive projection rebuild are removed. Existing public revisions, normalized value copies, v1 contacts/channels and v1/v2 settings serialization, dirty flags and 1800-second batch interval remain. Native Chat is not rebuilt on ordinary edits. Failed initial loads reset the native dataset; no partial dataset is published. Settings, scope, NVS identity and SD persistence remain owned by existing components.
- Only structurally valid adverts enter upstream Mesh::onRecvPacket and BaseChatMesh discovery callbacks. Pinned upstream checks signatures, own adverts, duplicates and known-contact replay timestamps. Manual discovery, per-type automatic addition, hop limit and oldest non-favorite overwrite use upstream rules. Bounds and optional fields are checked before the upstream advert parser. Non-advert traffic remains passive; no message decryption, ACK, forwarding, repeating or remote request handling. The native transmit gate independently permits only advert payload type.
- Self adverts are explicitly requested by phone CMD7 or owner mailbox `meshcore::send_advertisement(bool flood=false)`. No startup or periodic advert. Zero hop and flood use upstream helpers; valid UTC required, and no fabricated location/time. Location included only if sharing enabled and selected coordinates valid. Flood respects hash mode and configured scope. Scope HMAC is a narrow compatibility adapter matching the pinned TransportKey code because its header pulls in unsupported Arduino filesystem types. Actual wire interoperability still needs RF verification. Same or older UTC second after a queued self advert is rejected until the clock advances; retry after a second, or correct RTC rollback. Phone OK means queued, not RF success. Extreme airtime tuning that would overflow a signed delay is rejected for advert transmission rather than silently changing the duty-cycle setting.
- 128-entry volatile path cache: full key, latest accepted advert, encoded incoming path, UTC/monotonic timestamp, sender advert timestamp, RSSI/SNR; oldest observation evicted. No SD writes for paths, no substitution for outgoing route. Identical duplicate frames do not refresh it. Unknown replay suppression applies while the record remains cached. CMD42 returns upstream response 22 with UTC, encoded path length and path bytes.
- Companion discovery: standard 0x80 stored-contact key, 0x8A 148-byte unstored discovery, 0x8F removed key, 0x90 full. 32-entry bounded best-effort event queue; no durable event backlog, offline/session-changed/oversize events are dropped, command responses take precedence. Full contact push requires MTU >=151; no truncated pushes. Contact list remains authoritative for stored records. Existing generation-safe BLE transport is unchanged. Device info capability label `native-v2/4.6.2` identifies this development milestone, not a release version.
- Dispatcher retains TX ownership from queue through completion or timeout. RadioAdapter final CAD remains fail-closed. Owner handles IRQs and queued work with existing Option A deadline (20 ms only while packet work pending), no new task or permanent fast polling. Native noise-floor/AGC maintenance still unavailable. SD writes defer while packets outstanding. Explicit radio lifecycle operations, radio configuration and airtime-factor changes return retryable invalid-state while packets are outstanding, avoiding invalidating in-flight Dispatcher state; retry once pool is free. Existing 32-packet pool remains unchanged. No claim of regulatory authorization for configured RF settings; use the permitted local frequency, power and duty-cycle profile.

## Verification performed in packaging environment

GCC C++17 `-Wall -Wextra -Werror` with AddressSanitizer and UndefinedBehaviorSanitizer: 73 checks passed for the changed engine, storage and companion sources and existing packet pool using simulated upstream, radio, crypto and ESP interfaces. Tests covered missing SD, native tables, normalization/dirty revisions, manual/filtered/autoadd discovery, duplicate/replay and malformed input, simulated bad signature, full-table/favorite handling, all 400 contacts, slot 39 and 256-bit channel key, v1 file size/header and round-trip, v2 settings/scope, truncated load, 128-entry cache/eviction, no auto TX/no ACK, request/queue/completion/timeout/failure paths, simulated busy channel, location and flood path mode, scoped code layout (stub HMAC), CMD7/CMD42, discovery notification layouts, session and small-MTU handling. Owner/coordinator and both opt-in verification fixture configurations passed host syntax checks using interface stubs. The fixture adds five independent cache checks to the previous read-only verification (expected 23 checks on normal loaded dataset). These tests do not compile the actual upstream implementation, validate real signatures/HMAC, measure target RAM or reproduce SX1262 timing. Full dependency checkout and ESP-IDF toolchain unavailable in packaging environment.

## Target evidence and supplementary no-peer verification — 2026-12-01

The user supplied the initial 4.6.2 ESP-IDF 6.1.1 verification log, app `4aea6e1-dirty`, ELF `0f0fa05c3...`, compile time 11:06:11. Startup completed at 1868 ms; identity loaded, SD dataset loaded (0 contacts, 1 channel), SD released and powered down, LoRa and BLE active, native advertisement engine initialized. The original fixture finished 23/23, with 12,848 bytes worker stack and 2,064 bytes Main stack remaining. Full MeshCore Runtime is 119,824 bytes in PSRAM, including the 113,416-byte engine; total runtime allocation reduced by 40,984 bytes (25.5%) versus 4.6.1. Free PSRAM at BLE startup was 8,264,468 bytes; internal heap free after BLE request 227,239 bytes. BLE authenticated and reconnected with MTU 517; final summary 74 commands, 75 responses submitted, 0/0 response/transport failures. Two requested adverts queued and locally completed (2 sent, 0 failed); pool returned to 32/32 free, no invalid ownership or blocked TX. Eight structurally valid received packets, no accepted or rejected advertisements, so this log does not establish incoming advertisement processing or remote receipt of the transmitted adverts. SD write fixture was disabled. Actual sleep residency was not measured.

At the time of the supplementary test, the user had no second device available. The previously delivered supplementary ZIP changed only `hardware/hardware/HardwareVerification.cpp` and this document. It is an overlay on the already installed 4.6.2 source overlay, not an independent firmware release. No changes to the production engine, upstream submodules, scheduler, SD/NVS formats or hardware drivers. It uses the existing temporary 24 KiB verification task (after the original identity tests), an isolated PSRAM allocation for a real upstream `BaseChatMesh` instance, the production `PacketPool` and `AdvertCache`, deterministic fixture-only identities, a synthetic clock and an in-memory radio that cannot access the SX1262. The real upstream `createAdvert`, `Packet::writeTo`, Dispatcher receive parser and `Mesh::onRecvPacket`/BaseChatMesh signature and discovery handlers execute in the target build. No live database, SD, BLE or RF injection is used by this test. Temporary fixture identities and instance storage are wiped and freed, and the existing verification task deletes itself. Ordinary live firmware behavior continues independently.

The fixture checks 16 results: PSRAM allocation, manual discovery, duplicate rejection, corrupted signature rejection, self-advert rejection, auto-add, signed stale known-contact replay with different content, newer advert refresh preserving favourite/outgoing path, incoming path/reception metadata, device-type filter, maximum hop filter, accepted one-hop repeater, 400 stored-contact capacity, full-table refusal, oldest non-favourite replacement, and packet recovery/no TX. Full-table filler records are synthetic public keys; incoming adverts for full-table checks are genuinely signed on target. A failed or incomplete advert fixture fails the enclosing verification rather than continuing to write tests. The test-specific callback policy mirrors the pinned upstream/companion policy but does not invoke the production `NativeEngine::Chat` callbacks, RadioView pre-parser, unknown-peer replay guard, live Store/dirty revision updates or companion notification delivery. Those remain integration checks. Controlled peer-to-peer RF interoperability remains deferred to 4.6.7; live ambient network reception was subsequently observed (see below).

Fresh host verification of this supplementary fixture: GCC C++17 warnings-as-errors syntax checks with the existing simulated headers for both read-only and storage-write/BLE-restart build configurations; 16/16 simulated fixture checks passed under ASan/UBSan, using the actual PacketPool/AdvertCache but simulated upstream signature, radio and RTOS interfaces. Existing 73-check sanitized production regression binary rerun: 73/73 passed. All 14 original non-doc overlay files matched their saved source copies before editing the verification file. At supplementary delivery, actual target build, real Ed25519 test results and stack headroom were pending; the next section records the subsequently supplied target evidence. No GitHub writes.

The extended read-only verification fixture reports the following on a normally loaded dataset:

```text
ADVERT_TEST: FINISHED passed=16 failed=0 (isolated; no RF or SD access)
STORAGE_TEST: FINISHED passed=24 failed=0; worker stack free=... bytes; main stack free=... bytes
```

The additional `STORAGE_TEST` check is the overall signed-advert fixture result; it is not 16 new independent storage checks. If either summary reports a failure or deadline, retain the log for investigation. Do not expect live `ENGINE_TEST` advert counters or the real phone contact list to change as a result of the isolated fixture. The extended fixture passed on target. Live discovery and remaining verification limitations are recorded below.

## Extended target results and cleanup — 2026-12-01

The second user-supplied log (`Pasted text(9).txt`, app `4aea6e1-dirty`, ELF `21c6ed64a...`, ESP-IDF 6.1.1) confirms all 16 isolated signed-advertisement checks and all 24 enclosing read-only checks passed, with no reset or stack overflow. The enclosing count includes the isolated suite as one aggregate check. The real upstream cryptographic and protocol handlers executed on the ESP32-S3 using an isolated in-memory radio and database. Synthetic filler records exercised all 400 contact slots and the full-table/favourite policy. No synthetic data was written to SD or transmitted by this fixture.

After the isolated fixture completed at 2.969 s, the *live* production engine accepted three ambient RF advertisements at 46.259 s, 178.639 s and 405.869 s. Contacts and cached paths each increased from zero to three, dataset revision increased from 2 to 5, contacts dirty bit `0x02` was set, and the final BLE summary showed 61 commands, 65 responses submitted, 0/0 response/transport failures. One unsolicited notification submission is directly observed when the command count stays at 58 and the submitted count increases from 61 to 62 on the third accepted advert. This supports the live RF-to-database-to-BLE submission chain, but does not establish app UI rendering or full controlled peer interoperability. Final counters: valid RX 19, accepted adverts 3, rejected adverts 0, paths 3, discovery_dropped 0, pool free 32/32, high-water 1, exhausted/invalid/blocked TX 0. No local advert TX requested in this run; the earlier log established two local TX completions. No persistence completion appears in the second log (dirty flag remains set); the elapsed log is shorter than the ordinary 1800-second batch interval.

| Target measurement | 4.6.2 extended fixture |
|---|---:|
| Complete PSRAM Runtime | 119,824 bytes |
| Native engine (included in Runtime) | 113,416 bytes |
| Free PSRAM after BLE request | 8,264,468 bytes |
| Free internal RAM after BLE request | 227,223 bytes |
| Largest internal free block after BLE request | 147,456 bytes |
| Worker stack remaining | 12,848 / 16,384 bytes |
| Temporary verification task stack remaining | 19,972 / 24,576 bytes |
| Main stack remaining | 1,920 bytes |

Runtime allocation is 40,984 bytes (25.5%) smaller than 4.6.1. These measurements are observed snapshots/high-water marks, not stress-test guarantees. Main stack headroom decreased versus 4.6.1; retain the temporary verification task and continue monitoring stack margins as later fixtures grow.

### Cleanup and fresh host regression

- Consolidate the original 15-file 4.6.2 overlay and the two-file supplementary verification ZIP, replacing the earlier fixture and documentation. All 14 non-documentation files match the latest delivered bytes exactly, including the 13 production files and the extended fixture. No speculative C++ changes after successful target tests. No files need deletion.
- Review production ownership, snapshot publication, storage serialization, pending TX lifecycles, bounded queues/cache, advertisement-only gate and preserved final CAD. No temporary production verification hooks identified. Main and hardware CMake registration unchanged; hardware registers only hardware.cpp; Main exclusively selects the optional verification entry point. Production diagnostics remain useful. No upstream or hardware driver changes, no release/version increment, no GitHub write.
- Freshly compile and execute existing 73-check engine/storage/companion host harness from consolidated sources with GCC C++17 and ASan/UBSan; 73/73 passed. Freshly compile and execute 16-case isolated fixture harness; 16/16 passed. Owner/coordinator and both read-only and storage-write/BLE-restart fixture modes passed warnings-as-errors syntax checks. Host tests use simulated upstream and ESP interfaces; actual upstream and crypto results are from the watch log. Archive and source identity checked. ESP-IDF and full dependency checkout are unavailable locally; no new target build or flash during cleanup.
- Repository-wide documentation is supplied as a cumulative documentation-only diff against `4aea6e115` because the previous general-documentation diff was not included in the published tree. The full replacement MeshCoreEngine.md contains the detailed record. No source patches, test harnesses or build products are needed in the firmware checkout.

### Acceptance boundary

4.6.2 is accepted for the current sub-integration on evidence of the original and extended target fixtures, two local TX completions and three real received adverts with dirty contact updates and BLE notification submissions. Remaining checks: actual SD batch and restored contacts/channels after restart, phone UI discovery/path rendering and channel edits, controlled direct/flood/scoped RF delivery to another node, real busy-channel/CAD/timeout and sustained traffic, missing-SD/reload, independent radio restart and battery/light-sleep residency. These are deferred checks, not passes. Actual 4.6.2 production startup/reconnect remains the checkpoint gate. No messaging, ACK or repeater behavior enabled.

## Production checkpoint build — required before user upload

Apply the consolidated source ZIP at the repository root and the cumulative documentation diff if not already applied. Retain the opt-in fixture. Do not erase NVS or format SD. Explicitly reset cached build flags:

```powershell
idf.py -D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Expect the advertisement engine, continuous RX and BLE startup, existing identity, loaded dataset, no `STORAGE_TEST`, `ADVERT_TEST`, `BLE_TEST` or `ENGINE_TEST` fixture logs, and no autonomous self advertisement. Reconnect phone and check configuration. Uncommitted live contact edits can be lost when flashing before the dirty interval expires; allow a successful SD batch first if you want to keep those records. Record the normal startup log and let the user upload the checkpoint. Next milestone: 4.6.3 direct/channel messages and ACKs; ensure incoming messages are retained before generating ACKs.

## Reusable watch verification procedure (read-only fixture)

Back up local source changes and the existing SD dataset. Extract the full replacement/new source files in this ZIP into the existing published V2 project root; no files need deletion. Preserve NVS identity and submodule revisions. Run:

```powershell
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

1. Expect `MeshEngine: Native BaseChatMesh ready (advertisements)`, matching existing dataset counts, `STORAGE_TEST: FINISHED passed=23 failed=0` for the original fixture, or `passed=24 failed=0` after the supplementary fixture (also `ADVERT_TEST: FINISHED passed=16 failed=0`), on a normally loaded dataset, and `ENGINE_TEST` initialized=1 adverts=1 messaging=0. Initially no self adverts queued/sent. Verify heap and stack headroom. The fixture itself does not request TX.
2. Reconnect phone; verify settings, contact and channel reads/edits. From the phone request a zero-hop advert, then a flood advert (wait for a new UTC second). Confirm reception by another compatible device, including a real repeater path for flood. Expect queued/sent increments and pool_free=32 after each TX. Check scoped flood separately if configured. Verify sharing off excludes location; sharing on includes selected valid location.
3. Send adverts from a second node: manual discovery visible without storing, enabled eligible auto-add stores contact, newer advert refreshes it, old/duplicate does not; check path request and full key matching. Repeat with type and hop filters. Verify known contacts, favorites, and correct incoming versus outgoing path. Test signed malformed/replay rejection where test packets are available.
4. Check BLE commands during TX, pool recovery on TX start failure/timeout and channel busy; verify no TX on a busy channel despite upstream CAD timeout. Verify no incoming direct/channel message can trigger ACK or forwarding in this milestone. Real RF fault tests need a controlled test setup. Do not infer this from boot alone.
5. Verify contact/channel persistence after the normal dirty batch and reboot, or separately use the existing disposable SD fixture with a short configured interval. Never enable the write fixture on live data, erase NVS or format SD for routine testing. Test missing SD/reload and radio restart while idle, sustained traffic, BLE reconnect, actual sleep/wake and memory use. See the target evidence above; untested cases remain open.
6. Preserve the opt-in fixture and follow the production checkpoint procedure above after verified tests. User alone uploads the checkpoint. Messaging/ACKs remain 4.6.3, inbox 4.6.4 and sync 4.6.5.

---

The following retained 4.6.1 record describes the historical passive engine, not the current 4.6.2 behavior. Its pending publication/production startup was subsequently resolved by the user's 4.6.1 verification and upload.

# Historical record: 4.6.1 passive integration (superseded by 4.6.2)

Status (2026-12-01): native passive engine integration accepted on the watch (ESP-IDF 6.1.1; read-only fixture 18/18 passed; passive RX and duplicate observation verified). Original overlay + Fix1 + Fix2 consolidated, reviewed and host-regression checked. Production startup was verified before Fix2, which changes only the opt-in fixture. Final fixture-free startup of the consolidated checkpoint remains to be run by the user. This is a development checkpoint, not a release; 4.6 is still in progress. Only the user updates GitHub.

## Baseline and application

- V2 repository: `zebbel/meshcoreWatchUltraV2`, branch `main`, commit `20d7682895915f8a4653cd8b0fffa1dd629f9df5`.
- MeshCore submodule: `75b04ef06def54b348400cb1b138afb6749ffd4f` (unchanged).
- Monocypher submodule: unchanged.
- ESP-IDF target: ESP32-S3, existing ESP-IDF 6.1.1 configuration.

Extract the ZIP into the existing V2 project root, allowing the listed files to be replaced. The archive is an overlay, not a complete checkout. No files need to be removed. Do not extract into the upstream submodule or the original V1 repository. Check local changes and back up any modifications before overlaying the files. Initialize the already-pinned submodules if needed:

```sh
git submodule update --init --recursive
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF reconfigure
idf.py build
idf.py flash monitor
```

The verification is read-only with regard to the storage dataset (ordinary application behavior, including first-use identity initialization and existing scheduled saves, still applies). It does not transmit test messages. Use the existing port selection with `idf.py -p <PORT> flash monitor` when required.

Normal build after verification:

```sh
idf.py -D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Keep the normal settings/contact/channel write interval at 1800 s. The existing opt-in disposable-card write fixture remains available separately; do not enable it on a live dataset.

## Architecture addendum and design decisions

`MeshCorePort` compiles the pinned upstream `BaseChatMesh.cpp`, `AdvertDataHelpers.cpp` and `TxtDataHelpers.cpp` in place, without modifying or copying them. The small `compat/chat/Arduino.h` provides C library declarations and the decimal conversion used by the upstream helpers, not an Arduino framework. `compat/chat/base64.hpp` is a bounded compatibility decoder for the upstream 32-byte destination; the firmware does not use the string-based channel creation method in this stage. `MAX_CONTACTS=400` and `MAX_GROUP_CHANNELS=40` are PUBLIC compile definitions to maintain consistent BaseChatMesh class layout across components. Upstream-only source warning exceptions are scoped to the new chat sources.

New component `MeshCoreEngine` contains `NativeEngine`, a private derived `Chat : BaseChatMesh`, a `PacketPool` implementing upstream `mesh::PacketManager`, a monotonic millisecond clock, a read-only UTC clock adapter and passive radio facade. The native engine object is embedded directly in the existing PSRAM `Runtime`, including its 32 packets, queue metadata, upstream BaseChatMesh instance storage and official `SimpleMeshTables`. There is no separate production application task, timer, internal-RAM fallback or repeated heap allocation for these objects. No changes to the five-layer Main, existing scheduler, NVS/SD formats, hardware drivers, BLE command layouts or companion version advertising.

The existing Store remains authoritative during this feasibility stage. A private, read-only native contact/channel projection is populated from the Store on successful load and rebuilt only when its collection revisions change. Existing public commands, snapshots, dirty-file revisions and SD batch persistence retain their behavior. The native instance is destroyed and its object memory wiped on rebuild, preventing stale projected identities and secrets. Channel hashes are calculated by upstream `setChannel`; the Store already validates the upstream 128/256-bit key convention. Projection errors are surfaced in `EngineStatus`; previous raw RX and independent BLE configuration continue if initialization fails. The longer-term migration to a single authoritative BaseChatMesh runtime database must be designed and verified before enabling mutating application callbacks. This interim projection is not a second independently writable database.

## Passive RX gate — important limitation

4.6.1 is intentionally passive. The worker replaces its raw drain with the upstream Dispatcher/Chat loop when the native projection is initialized. The radio facade checks header, transport-code length, path encoding, payload length and supported version before handing raw frames to the upstream parser. The engine classifies valid frames and uses the official packet hash table for passive duplicate observations, then returns `ACTION_RELEASE`. It does NOT call `Mesh::onRecvPacket` for live application traffic yet. The facade independently rejects every transmit attempt, and does not start the radio a second time. No advertisement, discovery mutation, forwarding, ACK, direct/channel messaging, remote telemetry or message inbox is activated. In particular, it cannot acknowledge a message that would otherwise be discarded. The phone must continue to see the previously implemented 4.5 configuration and telemetry behavior, not a claim of messaging support.

Option A scheduling: existing owner notifications and radio IRQs remain the primary wake sources. The worker uses at most four RX passes, existing bounded command/BLE/SD work and an optional 20 ms service interval only for pending packet work. Passive RX uses zero additional flood delay; no outbound work is expected. Native noise-floor/AGC functions are unsupported no-ops; no permanent calibration/poll deadline is introduced for them. The native facade gates TX, so upstream private TX/CAD timeout handling is not validated by this stage. Full Option A timeout/airtime/ACK behavior must be evaluated before enabling live TX. Keep the final native CAD gate fail-closed in later milestones. No test hooks are inserted into the production engine.

Packet pool: 32 embedded packet objects, bounded free/held/inbound/outbound ownership, lower number means higher priority, FIFO for equal priorities, wrap-safe due checks, upstream total-count sentinel, exhaustion and invalid-operation statistics. Duplicate frees, foreign pointers and double enqueues do not corrupt the pool. Releasing a packet clears its buffers. The 160-entry upstream network duplicate table is volatile; application message duplicate/ACK behavior is not implemented here.

`meshcore::get_status().engine` is a sanitized coherent value snapshot. Its `initialized` means the passive native engine has been created; `messaging_ready` remains false. Pool occupancy and valid/malformed/duplicate RX, blocked TX, revision and projection counts are reported. Runtime PSRAM totals include the engine. Actual target measurements are recorded below; do not infer them from host object sizes.

## Verification record

Initial candidate checks in the packaging environment (historical; rerun results below):

- Five existing replacement files were reconstructed from their GitHub contents and each baseline matched its Git blob SHA before editing: `MeshCoreTask.cpp` (`880a5a65163e6e4a6dda93c7db1a90db849be4a6`), `MeshCoreApp.h` (`d43e2fe105c044f5854dd4ece8944b4ee6c88abe`), `MeshCorePort/CMakeLists.txt` (`1599da0064fe52d50de8a4cc136267660da3c0a0`), `meshcore/CMakeLists.txt` (`e7d12f2e5132ae09d2b22ec24b529a274bda1800`) and `HardwareVerification.cpp` (`ad17fb9ad8f11aa4f57ad06c3450ce0a25f1d5da`).
- 38 host checks passed compiling the new native engine and packet-pool code using GCC C++17 `-Wall -Wextra -Werror` and address/undefined-behavior sanitizers against simulated upstream, radio, storage and ESP-IDF interfaces. Checks include pool exhaustion/recovery, foreign/double free, duplicate enqueue, priority/FIFO and timer rollover, bounded Base64 decoding and decimal conversion, full-size simulated 400/40 projection, revision gating, four-frame receive budget, malformed and duplicate frames, radio-disabled state and failed projection recovery. The simulated upstream is not the actual upstream implementation or its cryptography. No target size, radio timing, actual hash/crypto behavior, or hardware results are inferred.
- CMake registration/configuration passed against a stand-in `idf_component_register` and placeholder upstream files; verifies helper source registration, compatibility includes, component dependencies and public array-size definitions. This is not a full ESP-IDF configure or build.
- Existing manual hardware verification entry point was extended with independent PSRAM packet-pool checks and passive engine startup/projection/status checks. The optional `ENGINE_TEST` summary uses existing monitor wake behavior and does not add a periodic battery diagnostic wake. Existing storage and BLE verification checks are retained. The initial fixture subsequently compiled on target; Fix2 resolved the verification-only stack overflow (see below).

### Target evidence — 2026-12-01

The user supplied the actual ESP-IDF build and serial logs for the three iterations. No target test is inferred from host simulations or a GitHub update.

- Initial build: CMake generated the component graph, but the local `hardware` component also compiled the alternate `HardwareVerification.cpp`, failing at `core.h`. Fix1 restores the explicit `SRCS "hardware.cpp"` registration; the verification entry point is selected exclusively by Main. No extra upward layer dependency is required.
- Production startup after Fix1: app `20d7682-dirty`, ELF `cb3922524...`, compile time 09:02:20; identity loaded, SD dataset loaded (0 contacts, 1 channel, clean), radio and BLE started, native engine passive. About 24 minutes of recorded BLE notification activity; no reset or panic visible. This does not demonstrate decoded messaging or sleep residency.
- First verification build: ELF `81be33f91...`; startup succeeded, but the Main task stack overflowed immediately after the identity test began. Exact offending crypto call could not be established from the corrupted backtrace. Fix2 moves the read-only identity/signature/shared-secret tests to a one-shot verification-only task with a 24 KiB stack, a static completion semaphore, bounded timeout, failure reporting and self-deletion. Normal Main and the 16 KiB MeshCore worker are unchanged.
- Corrected verification build: ELF `a7b9aca50...`, ESP-IDF 6.1.1. `STORAGE_TEST: FINISHED passed=18 failed=0`; independent PSRAM packet pool exhausted and recovered, queue priority/FIFO and deadline wraparound passed, public identity matched NVS, signature and shared-secret checks passed, native projection and idle pool status passed. SD write fixture disabled. `ENGINE_TEST` later reported valid=2, duplicate=1, malformed=0, pool_free=32, high=1, exhausted=0, invalid=0, blocked_tx=0. Valid means structurally accepted packet, not authenticated/decrypted message; duplicate is included in valid count. Phone authenticated/ready, MTU 23; 48 commands, 49 responses queued and submitted, 0 response/transport failures in this log. Submission is not app-level receipt proof.

| Target measurement (corrected fixture) | Observed value |
|---|---:|
| Total PSRAM installed | 8 MiB |
| MeshCore runtime allocation (includes engine) | 160,808 bytes |
| Native engine object (includes pool/projection) | 90,960 bytes |
| PSRAM free after BLE startup | 8,221,460 bytes |
| Internal heap free after BLE request, before temporary verification | 227,287 bytes |
| Internal heap free at authenticated link | 227,131 bytes |
| MeshCore worker stack low-water remaining | 12,672 of 16,384 bytes |
| Temporary identity worker stack low-water remaining | 20,960 of 24,576 bytes |
| Main stack low-water remaining | 2,256 bytes |

These are observed snapshots/high-watermark readings, not lifetime limits or stress measurements. The temporary task is created only in the verification entry point and calls `vTaskDelete(nullptr)` on completion. Its resources are reclaimed by FreeRTOS idle processing. No production stack size increase is required.

### Cleanup review and regression — 2026-12-01

- Consolidated all fourteen non-documentation files from the original overlay and both fixes, applying Fix2 over the earlier fixture. The thirteen original non-documentation files plus Fix1 CMake registration are retained byte-for-byte from their latest delivered revision. No speculative C++ changes after the successful target run. The review found no temporary production fixture hooks to remove. The isolated fixture and its useful counters are retained, not compiled in normal Main. No secret/key/PIN logs in the new production engine; verification-only public-key and PIN diagnostics remain isolated. No upstream source, hardware driver, persistent format, SDK configuration, or version change.
- Fresh GCC C++17 engine/packet-pool host regression: 38 checks passed with warnings-as-errors and ASan/UBSan, using the existing simulated upstream/radio/store and ESP interfaces and the actual consolidated engine/pool files. Fresh seven verification-flow scenarios passed with ASan/UBSan (success, allocation/semaphore failure, identity/signature/shared-secret failure, timeout/late completion). This harness uses stubs and excludes the independent pool fixture; that pool is covered by the engine regression and actual 18/18 target fixture. No claims of actual RTOS behavior from the host tests.
- Fresh CMake stand-in registration check passed (pinned helper source list, public capacities, component requirements). Production and verification source-selection checks passed; hardware compiles only `hardware.cpp`, Main selects one entry point. The stand-in is not ESP-IDF. All delivered non-documentation files match the tested overlay + fixes; archive integrity checked. No binaries, build outputs, local SDK config, test harnesses or upstream source in the ZIP.
- Local ESP-IDF and full dependency checkout are unavailable in the packaging environment, so no new ESP-IDF compile or watch run during cleanup. Final production boot with all verification flags OFF, default write interval and phone reconnect remains the user-side gate before uploading. Keep NVS/SD data and existing submodule pins; do not erase or reformat anything for cleanup.

### Scope accepted and still open

4.6.1 native passive engine is accepted for the current sub-integration: native target compile, startup, 18/18 read-only fixture, passive RF reception, duplicate observation and BLE command traffic verified. Only the user performs the GitHub checkpoint; this package has not been committed or published. Real packet authentication/decryption, contact/channel discovery mutations, advertisements/TX/CAD, full Option A timeout/airtime/ACK behavior, application messaging, and the 1,000-message inbox are later milestones. Large on-device contact/channel datasets, live projection edits, malformed RF input, sustained traffic, SD writes/contention, runtime reload/missing SD, independent restart and battery/actual light-sleep regression are not newly proven here. Keep prior milestone evidence separate. No premature activation of the packet-specific upstream application handlers.

## Reusable target verification procedure (read-only fixture)

1. Build with the read-only verification flags above. Confirm there is no Arduino framework dependency and that the pinned upstream chat sources compile.
2. Flash the watch with its current SD card. Look for `MeshEngine: Native BaseChatMesh ready (passive)` with the expected contact/channel counts, 32 packets and measured PSRAM bytes.
3. Expect the existing `STORAGE_TEST: FINISHED ... failed=0` plus the new native engine and independent packet pool PASS checks. `ENGINE_TEST` should report initialized=1, messaging=0, pool_free=32, invalid=0, blocked_tx=0. RX counters may still be zero until RF traffic arrives.
4. Observe existing real MeshCore traffic on the configured frequency; valid RX should increase, repeated identical packets may increase duplicate RX, and the pool should return to 32 free. Malformed counts may be nonzero on unrelated traffic. Do not interpret passive packet validation as successful decryption or message reception. No RF TX should be generated by the new engine.
5. Reconnect the official phone app, verify configuration, telemetry, existing contact/channel edits and readback, and look for the matching updated projection revision/counts. Check that existing identity and persisted data remain unchanged after restart except intentional user edits. Verify automatic RX/companion startup, independent stop/restart and missing-SD handling using the existing workflow.
6. Record actual free internal heap/PSRAM, stack watermark and behavior under sustained RX/SD/BLE traffic; test battery disconnect/reconnect and sleep/wake as appropriate. Do not treat successful boot as proof of sleep or RF interoperability.
7. Build the production configuration with fixture flags OFF; verify normal startup and no fixture log/PIN output. Record actual results before the user uploads the checkpoint. Do not enable verification by default.

## Agreed future application inbox (not implemented in this overlay)

1,000 volatile PSRAM messages shared across channel and DM conversations; full public keys for DM identity, stable non-secret channel identity; incoming/outgoing records including phone-originated sends; independent companion sync and watch visibility; configurable 24-hour default retention, automatic expiry, oldest-first overflow with drop statistics, no manual deletion and no SD message persistence; all records including unsynchronized ones lost on restart. The previously discussed 30-day persistent history is superseded. No message is removed merely because it was submitted to the phone. On overflow, remove the oldest record globally even if it has not been synchronized; invalidate any pending synchronization reference safely and count losses. Keep unsynchronized incoming records until phone submission where capacity permits; once submitted, expiry is independent of watch read state. A phone sync does not establish that the phone user read or saved the message. Opening the watch message screen resets the notification counter without deleting messages. A later implementation must use monotonic reception time for retention, maintain identity-safe grouping and avoid duplicate application entries on DM retries without suppressing necessary ACKs. This historical 4.6.1 gate was satisfied and 4.6.2 now implements authoritative tables and advertisement handling. The future inbox remains pending.

## Development checkpoint workflow (user-approved)

After each verified 4.6 sub-integration: consolidate the source overlays, review and remove only unnecessary or temporary production code, retain opt-in tests, document actual results and outstanding checks, rerun available regressions, deliver full replacement/new source files in a ZIP. The user alone commits, pushes, merges, creates PRs or releases on GitHub. Intermediate checkpoints are not firmware releases; do not increment a release version for this cleanup. Review all interactions again at 4.6.7. Use the user's uploaded checkpoint as the next baseline.

4.6.2 live protocol, advertisements and discovery; 4.6.3 DM/channel messaging and ACKs; 4.6.4 volatile conversation inbox; 4.6.5 companion message sync; 4.6.6 advanced companion commands; 4.6.7 integrated regression. Future updates must retain the official MeshCore source unchanged, prefer upstream public interfaces and BaseChatMesh helpers, pin tested revisions, isolate ESP-IDF adapters, and check protocol compatibility and persistence on each upstream update. The 4.6.1 projection was transitional; 4.6.2 replaces it with the sole upstream runtime database.

4.6.4 cleanup note: watchdog-free target rerun completed all four suites. No production code change during cleanup; physical SD retention persistence explicitly deferred. Follow the current fixture-free build instructions in MeshCoreInbox.md. Final production startup and user publication remain pending.


## Optional 4.6.5 live-sync verification path

The separately opted-in `MESHCORE_VERIFY_LIVE_SYNC` macro adds a bounded owner command and one-shot RadioView RX frame for three encrypted Public-channel test messages. It is not a production packet injection API. Use the actual upstream group datagram builder with a currently configured official Public PSK and valid local UTC, serialize/release the packet, then call the ordinary Dispatcher loop with synthetic RX and physical TX blocked. The pool must be empty at entry; any unexpected queued outbound packets from that isolated pass are discarded and the test fails. Capture the newly retained stable message ID from the ordinary receive callback, without changing its read/sync flags. BLE transfer, expiration, and EventBus remain production paths. No private identity, contact, channel or SD mutation for the test. The Main monitor is finite and waits for actual connection/disconnection and same-session submission state. Excluded in ordinary production builds; see MeshCoreSync.md for the opt-in commands and successful target results.


### 4.6.5 cleanup note (2026-12-01)

Target compilation, all five isolated suites, and the opt-in connected/offline/reconnect Public-channel app test passed. The user confirmed that all three named messages appeared exactly once in the official app. Fixture-free production startup and user GitHub update remain pending; controlled physical RF-to-app and private/signed app synchronization are deferred. See MeshCoreSync.md for evidence and production commands. All 16 source/build files retained byte-for-byte from the latest delivered overlays. The optional live-sync fixture stays opt-in; explicitly set MESHCORE_HARDWARE_VERIFICATION, MESHCORE_VERIFY_LIVE_SYNC, MESHCORE_VERIFY_STORAGE_WRITES and MESHCORE_VERIFY_BLE_RESTART OFF and use the normal 1800-second SD interval for production. See the current MeshCoreSync.md and MeshCoreCheckpoint.md rather than older milestone-specific build/status instructions above. No message persistence, upstream changes or GitHub writes.

## 4.6.6 advanced commands (candidate)

NativeEngine retains one advanced request, one result frame, a 128-entry volatile signed-advertisement cache and a 16-entry connection table alongside the independent MessageTracker/MessageInbox/MessageSyncIndex. Upstream packet generation, signature checks and encrypted response/path callbacks are reused; native scheduling adapts the upstream keepalive packet/token/interval policy to monotonic deadlines rather than accessing its private connection table. Deadline includes advanced timeout, next ping and connection expiry; due SD writes defer while a request is active. Validate incoming response envelopes and extra PATH payload bounds before upstream parsing. Matched path discovery reports both paths without updating the saved route, matching pinned companion behavior. Native request cancellation never frees Dispatcher-owned packets. No new task, SD schema, upstream modification, RF forwarding or idle polling. Full scope and remaining test gates: **MeshCoreAdvanced.md**. Target runtime/stack measurement pending; no claim of target compilation or live remote response at this checkpoint.

## Region scope selection and full companion protocol target

`ScopeSelection` is a small owner-only session state with a 16-byte override and explicit-unscoped flag. `advanced_session` clears on inactive or changed generation, including APP_START reset; `destroy_chat` also clears. The existing scoped flood callback chooses override, saved default, or no scope at packet creation, but self adverts explicitly select saved default. Upstream direct routing and already queued packet bytes unchanged. The HMAC calculation now lives in `ScopeTransportCode.h` and is shared with the verification known-answer fixture. No new task, SD schema, region database or idle polling. This is the first expansion toward complete v14 companion parity, not a completed version-14 implementation. See MeshCoreProtocolV14.md for current inventory, host evidence and remaining target tests.


## 4.6.6c data-plane checkpoint

4.6.6c adds BinaryRepository (64) and DataPushQueue (8), shared strict packet parser/queue helper, upstream raw/control and group-data callbacks, raw RF logging before envelope rejection, and Dispatcher-backed stats. All storage remains RAM-only except unchanged existing settings/contacts/channels. Packet send uses upstream composition and the same final CAD gate, with no new tasks. Text sync cache is unchanged except combined binary candidate selection. Target and actual RF tests pending; detailed evidence in MeshCoreDataPlane.md.

## 4.6.6d checkpoint

NativeEngine adds 32 CLI records in PSRAM, shared CLI packet composition and transient-peer lifecycle over upstream reserved slots. No permanent task or SD schema change. Clear temporary slots in place only after Dispatcher releases callback references, restore after manual discovery if needed, preserve promoted contacts. CLI receive cannot affect text counters and has no automatic execution. Generic known-peer responses are bounded and tag-collision guarded. See MeshCoreRemoteCLI.md; target pending.

## 4.6.6e partial remote execution and lifecycle

4.6.6e Part 1 target accepted (ELF `34ee430b8...`, ESP-IDF 6.1.1): LOCAL 17/17, enclosing STORAGE 34/34 and all previous suites passed. Runtime PSRAM 640656 B, native engine 633040 B, after BLE internal free 226331 B, PSRAM free 7729940 B; worker/Main stack free 12704/1424 B. 108 contacts/two channels restored, clean; 48 commands/157 responses submitted, no reported failures. Part 2 implements guarded factory reset with new identity, persistent card-bound recovery marker, exclusive BLE bond ledger, and real PMU shutdown. Target compilation and isolated RESET 17/17, STORAGE 35/35 pending. Unknown/shared bonds refuse reset; normal startup may persist ownership metadata. No actual destructive verification, SD formatting, version bump or GitHub writes. See [MeshCoreResetLifecycle.md](MeshCoreResetLifecycle.md) for precise policy, implementation and test limits. Protocol v7 remains advertised until 4.6.6f conformance audit.


## 4.6.6f candidate — inbound telemetry and RX-delay behavior

Known permanent authenticated peers may request telemetry type 3. Shared permission helper applies mode, contact flags, inverse mask, base requirement and extra location-sharing gate before sampling cached/platform measurements outside the snapshot mutex. Upstream creates tagged encrypted direct/PATH responses. Unknown/anonymous inbound requests are not served. RX delay now uses pinned score formula bounded at 32 seconds; metadata follows pool slot across delay/reuse. Receipt timestamps retain processing-time semantics. Existing pending-packet wake policy and mandatory final CAD remain unchanged; no new task. Nonzero delay can postpone storage/lifecycle operations because inbound queue is busy. Target integration remains pending. See [MeshCoreProtocolConformance.md](MeshCoreProtocolConformance.md).

## 4.6.7b implementation organization

NativeEngine methods now live in `MeshCoreEngine.cpp`, `EngineReceive.cpp`, `EngineDataset.cpp`, `EngineMessaging.cpp`, `EngineSync.cpp`, `EngineScope.cpp`, `EngineAdvanced.cpp`, and `EngineData.cpp`; shared private helpers in `EngineInternal.h`. All original engine method bodies relocated without changing public class layout. Binary/CLI slot mechanics share `RepositorySlots.h`; distinct ID and resolution policies remain. See `MeshCoreRestructuring.md`; target verification pending.
