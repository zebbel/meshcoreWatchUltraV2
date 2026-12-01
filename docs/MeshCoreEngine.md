# MeshCore native chat integration — 4.6.1 clean checkpoint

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

1,000 volatile PSRAM messages shared across channel and DM conversations; full public keys for DM identity, stable non-secret channel identity; incoming/outgoing records including phone-originated sends; independent companion sync and watch visibility; configurable 24-hour default retention, automatic expiry, oldest-first overflow with drop statistics, no manual deletion and no SD message persistence; all records including unsynchronized ones lost on restart. The previously discussed 30-day persistent history is superseded. No message is removed merely because it was submitted to the phone. On overflow, remove the oldest record globally even if it has not been synchronized; invalidate any pending synchronization reference safely and count losses. Keep unsynchronized incoming records until phone submission where capacity permits; once submitted, expiry is independent of watch read state. A phone sync does not establish that the phone user read or saved the message. Opening the watch message screen resets the notification counter without deleting messages. A later implementation must use monotonic reception time for retention, maintain identity-safe grouping and avoid duplicate application entries on DM retries without suppressing necessary ACKs. Next gate: fixture-free checkpoint startup, user GitHub update, then 4.6.2 authoritative contact/channel design and live advertisement/discovery integration.

## Development checkpoint workflow (user-approved)

After each verified 4.6 sub-integration: consolidate the source overlays, review and remove only unnecessary or temporary production code, retain opt-in tests, document actual results and outstanding checks, rerun available regressions, deliver full replacement/new source files in a ZIP. The user alone commits, pushes, merges, creates PRs or releases on GitHub. Intermediate checkpoints are not firmware releases; do not increment a release version for this cleanup. Review all interactions again at 4.6.7. Use the user's uploaded checkpoint as the next baseline.

4.6.2 live protocol, advertisements and discovery; 4.6.3 DM/channel messaging and ACKs; 4.6.4 volatile conversation inbox; 4.6.5 companion message sync; 4.6.6 advanced companion commands; 4.6.7 integrated regression. Future updates must retain the official MeshCore source unchanged, prefer upstream public interfaces and BaseChatMesh helpers, pin tested revisions, isolate ESP-IDF adapters, and check protocol compatibility and persistence on each upstream update. The temporary projection is a transitional design, not approval of two writable contact databases.
