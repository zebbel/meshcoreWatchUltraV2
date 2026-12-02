# MeshCore 4.6.7d — Integrated regression, first target candidate

> **Current status — 2026-12-02:** 4.6.7d Part 1 target accepted: 284/0, including 35/35 integration checks. See [4.6.7e current production baseline](MeshCoreProductionBaseline.md) for authoritative evidence, outstanding coverage and current build instructions. The original implementation-time text below is retained as historical evidence.


Status: source candidate, target compilation and regression pending. Apply after the complete 4.6.7c source overlay. GitHub baseline `ea5742feebb79376613d3c534b581971aa8928e9` remains 4.6.7b; the local 4.6.7c overlay is the actual development baseline. No release, GitHub writes, SDK/submodule change or production feature change.

## Accepted 4.6.7c baseline

User-supplied target log `Pasted text(4).txt` (ESP-IDF v6.1.1, ELF `d1cfdf2c9...`, 2026-12-02 13:48:46): 249 reported checks passed including aggregate checks, no failures, advertised protocol 14. Runtime allocation 641064 B, native engine 633440 B, internal free after BLE request 226451 B, PSRAM free 7729940 B; owner/Main/identity verification stack remaining 12560/1488/17732 B. Existing identity, 108 contacts, two channels, clean dataset; 49 BLE commands and 158 responses submitted, zero reported failures. Physical RF reception not observed. Ordinary production target build not established by that log.

## First D increment

- Add `main/verification/VerifyIntegration.cpp` and `IntegrationStateChecks.h`, compiled only by the existing alternative verification Main. Use the existing temporary verification worker and its existing stack; no new permanent task or test-only production API. All large fixture allocations are temporary PSRAM; no live identity, channel keys or datasets are used by the isolated fixtures. The live portion only reads public snapshots; normal firmware activity can still perform ordinary persistence or RF operations independently.
- 18 state-machine checks compose the actual 16-slot command FIFO, lifecycle preparation, scope selection, sync transfer and waiting latch, and signing session. FIFO rejection/wraparound and payload wipe; admission/flush/IRQ/stop fault sequencing via simulated callbacks; generation and completion guards; invalid append, overflow, timeout and generation invalidation with full signing scratch wipe. Signing callback is a mock; existing LOCAL_TEST covers genuine cryptography. One additional assertion checks the temporary signing scratch allocation.
- 14 mixed-fixture checks use the existing independent upstream `MessageFixture` pair, real repository and frame helpers, and fake radios on target: interleaved direct text/ACK, channel binary and CLI data; legacy and modern frames, failed/old-generation completion, missing/replaced channel routing, chronological merge, exact ID completion, separate repository eviction, delayed RX signal across outbound clock wrap, packet pool recovery and staged received-notice queue saturation. No actual RF, BLE notification delivery, persistent writes or new live message injection in this suite. Fixture channel identity is the existing synthetic `channel[0]=1` convention, not a live channel HMAC.
- Two checks sample the live public read API 48 times on the existing worker. Verify dataset counts and bounded reads at unchanged revisions, inbox counter invariants and out-of-range guards. Yield one tick each sample. Report maximum elapsed sampling duration (includes scheduling and all getters; not a mutex hold time). A stable revision is required at least once. Owner is running, but actual concurrent mutation or traffic is not guaranteed by this probe.
- Integration has its own 35-check result and log tag. The original 20 protocol checks run first; their fixture is destroyed and returns before integration starts. The protocol verification wrapper calls the new suite, so its successful 20-check result also requires the integration result to have exactly 35 passes and zero failures. A failed/incomplete integration adds one failed count to the existing protocol gate; this avoids replacing the large alternate Main runner or changing previous aggregate counts. If baseline protocol fails, integration is explicitly skipped. This is a verification-only orchestration choice, not a protocol behavior change.

## Packaging checks actually run

- C++17 `-Wall -Wextra -Werror`, ASan and UBSan: 18/18 state-machine assertions, using exact GitHub blob-matched copies of CommandQueue, MessageSyncSession, SigningSession, ScopeSelection, LifecyclePreparation; SDK errors simulated.
- Full new `VerifyIntegration.cpp` compiled and executed with host adapters for upstream packet transfer, public live snapshot reads, allocator and scheduler. 35/35 planned checks passed; the actual MessageInbox, BinaryRepository, CliRepository, RepositorySlots, MessageSyncIndex, MessageSyncFrame, associated data/config headers, and PacketPool header/implementation also matched the pinned GitHub blobs. Host delivery/ACK, command parser/queue adapter, identity, live snapshots, PSRAM and scheduler are simulated; no real target crypto, BLE, physical RF, FreeRTOS locking or actual public snapshot timing claim. This host run includes the 18 state-machine cases, not 35 additional independent cases. Host-only harness not included in production or overlay.
- Mock CMake component registration passed ordinary, verification, and live-sync source-selection checks. `VerifyIntegration.cpp` is absent from ordinary source list. This does not establish an actual ESP-IDF ELF or link result. The actual SDK and complete upstream checkout are unavailable in this packaging runtime. The two replaced baseline files were checked against the exact prior C ZIP. No full target build or earlier 249-case fixture rerun here.

## Target verification

Extract the complete changed files in this ZIP into the existing project root (after 4.6.7c), overwrite the two replaced files, preserve sdkconfig and pinned dependencies. Do not erase NVS. Use the existing card. Keep destructive verification flags OFF.

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Expected: all original counts 16/15/15/20/17/10/38/28/17/17/20/36, total 249 including aggregate checks; separately `INTEGRATION_TEST: FINISHED passed=35 failed=0 expected=35`. Overall 284 reported passes if all suites complete, zero failures, advertised=14. The integration log appears before the existing PROTOCOL_TEST summary. Connect phone normally, do not trigger lifecycle or storage writes. Record actual test failures, allocation and stack measurements, and snapshot elapsed sample. If integration fails, the existing aggregate protocol/storage acceptance gate will fail as well; inspect the INTEGRATION_TEST labels for root cause.

## Still open in 4.6.7d

This is the first integrated-regression increment, not the complete D acceptance matrix. Actual simultaneous public readers and owner mutations with controlled traffic, worst mutex hold measurement, sustained live BLE/owner/RF fairness and final CAD, connection changes at each real parser/transport response stage, live EventBus saturation and startup race recovery, actual Store mount/write/release mock errors, dirty deadline and ACK coexistence, full owner lifecycle/recovery/journal/bond failure injection, repeated real reconnect/memory/stack stress, combined inbound telemetry/CLI authorization, opt-in live-sync target run and ordinary ELF fixture-symbol exclusion remain open. Prior isolated suites still cover relevant subsystem behaviors; they are not substitutes for these cross-component checks. Real destructive reset, PMU shutdown, SD power-cut durability, physical RF/repeater interoperability, GPS and battery sleep remain deferred. Proceed with the remaining D matrix after this target gate, then 4.6.7e final documentation/normal startup. No user GitHub update or release is performed by this delivery.
