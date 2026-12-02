# MeshCore 4.6.6c — companion data plane and statistics

## Scope and baseline

Approved 2026-12-02 (1:A, 2:A, 3:B): separate 64-entry volatile binary repository, retain the existing 1,000-entry text inbox; automatically forward raw received frames to an authenticated companion with eight bounded low-priority data-push slots; remove binary records only after same-session successful Bluetooth host submission. No message-history SD writes, no new permanent task, no periodic sampling. Reference is pinned upstream `75b04ef06def54b348400cb1b138afb6749ffd4f` (companion protocol v14). This is an incremental overlay on the tested 4.6.6b source plus Fix1. It is not complete v14 conformance and continues to advertise v7, including the existing 80-byte DEVICE_QUERY frame. No firmware release version or SDK/submodule change. Real repeaters are currently out of range; user deferred physical repeater tests and declined another live simulated repeater fixture.

## Commands and wire format

All sizes below include the command byte unless stated; integers little endian. See the upstream `examples/companion_radio/MyMesh.cpp`, `src/Dispatcher.cpp`, `src/Mesh.cpp`, and `src/helpers/BaseChatMesh.cpp` at the pin. `PacketData.h` validates the complete frame before any path/payload reads, allocation or upstream parser; `PacketDataQueue.h` composes and queues via the actual upstream API and existing 32-packet pool. Commands enter the existing authenticated owner callback. Success (0) means exactly one packet queued, not RF transmission or delivery. Radio availability and safe tuning required. Queue ownership checked, rejected oversized or failed compositions released. All TX remains through Dispatcher and the native mandatory final CAD gate. No direct driver transmission path.

| ID | Input after command | Behavior |
|---|---|---|
| 25 | encoded path length, path bytes, 4–184 payload bytes | `createRawData`, `sendDirect`; no flood mode |
| 55 | 1–184 control payload bytes, first byte high bit set | `createControlData`, `sendZeroHop` |
| 62 | channel index, encoded path length (0xff for flood), path bytes if direct, uint16 data type, 0–165 payload bytes | `sendGroupData`, upstream channel encryption, current selected/default/unscoped region only for flood; type zero reserved |
| 65 | priority byte, complete raw v1 MeshCore packet | upstream `tryParsePacket` and `sendPacket`; honors original route, transport codes, payload and priority; no region rewriting |
| 56 | exactly one stats subtype 0/1/2 | real owner snapshot and radio statistics, response 24 |
| 10 | none | oldest eligible text or binary record, response 27 (0x1b) for binary, existing 7/8/16/17 text or 10 if none |

Path length is the encoded hash size/count (hash size 1–3, at most 64 path bytes), not a direct byte length. Raw envelope validates v1 header, minimum complete route/optional transport-code header, encoded path, nonempty payload <=184 and total <=255. As in earlier native receive validation, reject zero-length raw payloads even though upstream's generic parser may allow them. Command 65 allows structurally valid raw v1 frames including reserved type numbers, as the upstream raw sender does; native receive still drops unsupported types after raw logging. It does not claim semantic validity of every application-supplied payload. Malformed commands use native illegal-argument mapping (including invalid/flood path for 25 and reserved/non-high-bit control types), not upstream's more permissive malformed-frame behavior. Only configured channels can send; unknown slot returns not-found. Group data decrypted header validated before upstream callback (type nonzero, declared length within plaintext and <=165; zero-length data supported); padding not copied. Direct raw/control data has no application-level encryption imposed by MeshCore. Group binary uses upstream encryption/MAC and packet duplicate table; identical datagrams can be suppressed by upstream just as other identical packets are. Do not invent application-level ACKs or retries.

## Binary repository and synchronization

`BinaryRepository.h` embeds 64 copied records in PSRAM Runtime. Each has a separate boot-local ID (high bit set; text IDs occupy low namespace), opaque channel ID computed by existing keyed channel identity, uint16 type, exact bytes and length, encoded path and quarter-dB SNR, and preceding latest text receive ID. No sender/timestamp is invented for binary datagrams. Oldest inserted binary record evicted on capacity; count it, including unsynchronized loss. No age expiry before sync, no SD persistence, no text history, no conversation/unread/new-message events or counters. All binary records disappear at reboot. Unknown/replaced channels remain pending but ineligible until the same original channel identity maps to a configured slot, then sync with that current slot. First matching channel slot as upstream. No secret in repository or public snapshot.

Combined selection compares oldest eligible text and binary records using the binary record's preceding text receive ID, giving exact owner insertion order even if monotonic timestamps tie. The binary ID is held in the existing `SyncTransfer`; `MessageSyncCandidate` carries copied binary data. Combined arrival sequence rearms existing `0x83` waiting latch after app initialization. The existing text selection revision cache and channel remapping remain. Response bytes: `[27, snr_q4, 0, 0, channel_slot, path_len, type_lo, type_hi, data_len, data...]`; direct path flag 0xff; maximum 174-byte response. This frame is not version-gated, matching upstream. No truncation. Same-session successful Bluetooth host submission removes exactly that binary ID; queue acceptance, failed submission, lost session, timeout and insufficient MTU retain it. Eviction while a frame is in flight cannot remove a new record in a reused slot. Phone persistence/receipt is not acknowledged, and arbitrary interrupted delivery is not guaranteed exactly-once. Ordinary text sync marks the original record synchronized and retains it per configured retention, as before.

## Best-effort receive pushes

| Code | Frame |
|---|---|
| 0x84 | code, signed SNR*4, signed RSSI, 0xff, original custom payload |
| 0x88 | code, signed SNR*4, signed RSSI, entire raw received frame (up to 255 bytes; max frame 258) |
| 0x8e | code, signed SNR*4, signed RSSI, encoded path length, control payload |

Log raw RF input at RadioView before envelope validation, including rejected/duplicate frames, preserving native raw receive filtering (do not log synthetic live-sync injection as real RF). Semantic raw/control pushes use upstream callbacks; neither is retained offline or inserted in the text inbox. `DataPushQueue` has eight total slots shared by these three push types. Semantic raw/control frames have priority over diagnostic logs, may evict oldest log on saturation; logs never evict a semantic frame. If full of semantic frames, drop new semantic frame; drop new log if full. The queue is authenticated-session-local, cleared on disconnect, APP_START reset or generation change. No offline accumulation. Saturation/session-discard counts and transport-drop counts are exposed separately in EngineStatus/CompanionStatus. The companion first services commands, confirmations, advanced results, discovery and waiting notifications, then data pushes. A best-effort data push that cannot be accepted by transport (congestion, MTU, generation etc.) is dropped immediately instead of blocking subsequent commands for the normal response timeout. An already accepted frame cannot be preempted; the existing single-outstanding-frame discipline and bounded submission timeout still apply. No guarantee of lossless raw logging under load. Diagnostic payloads/keys/passwords are not printed to serial logs.

## Statistics

Response 24 subtypes use exact little-endian lengths 11 (core), 14 (radio), 30 (packets). Core: battery mV, uptime seconds, actual upstream Dispatcher error flags, outbound queued count (not held transmission). Radio: unavailable noise floor 0 per upstream default, cached last signed RSSI/SNR*4 (0 before a valid sample), calculated completed TX and RX airtime rounded down to seconds. Packet stats: actual radio RX/TX counts, actual upstream Dispatcher sent-flood/sent-direct/received-flood/received-direct counts, radio receive errors. RadioAdapter reports TX completion only on real success. Route RX counts represent parsed packets, including duplicates, not unique messages, and may differ from raw radio RX. Noise floor not measured; no artificial RF sampling. Use existing owner snapshots, no extra task. Counters are volatile, 32-bit upstream values; no persistent statistics. Native `DATA_TEST` monitor prints binary received/pending/evicted, queued data TX, flood/direct completions and dropped push counts without payload content.

## Verification

Previous 4.6.6b target evidence: Dec 1 2026 ESP-IDF 6.1.1, ELF `7fdbf6286...`, app `50963da-dirty`: ADVERT 16/16, MESSAGE 15/15, INBOX 15/15, SYNC 20/20, ADVANCED 17/17, SCOPE 10/10 and STORAGE 31/31; all zero failures, no reported watchdog/panic. Runtime 616584 B PSRAM, engine 609016 B; free internal after BLE request 226471 B, largest 147456 B, free PSRAM 7762708 B, worker/Main/verification remaining stack 12560/1632/19804 B. 18 contacts, two channels, clean dataset, authenticated BLE and 48 commands/67 responses at last BLE summary with zero reported failures. Physical scoped RF behavior not demonstrated. Scope and advanced suites accepted in isolation. Last verified published main baseline is 4.6.5 commit `50963dac381bb93cbdec5b6accc2f5e778a44b00`; a separate 4.6.5 fixture-free log not supplied. This delivery reconstructed the tested 4.6.6b sources from the original overlays in order, not an assumed GitHub update.

Fresh host results at 4.6.6c delivery (C++17 -Wall -Wextra -Werror, ASan/UBSan): extracted actual `verify_data_helpers` 22/22, actual previous inbox fixture 15/15 (62 deliberate delay calls), sync fixture 20/20, scope fixture 10/10 (OpenSSL HMAC adapter), and actual companion parser linked against simulated delayed BLE/Store and real repository/merge/serialization helpers, 95 assertions/34 submission attempts. Covers all four send IDs, stats layout, malformed input, text/binary order with equal timestamps, binary queue vs actual submission, failure/disconnect, channel remap/MTU retry, best-effort diagnostics priority/congestion. Actual engine syntax checked in ordinary and live-sync-enabled modes, actual companion parser syntax and extracted isolated packet fixture syntax checked against temporary declarations of inspected interfaces. Initial harness compile collision with POSIX `index` fixed in temporary test only, rerun passed. Full prior integration harnesses, complete owner/FreeRTOS build, upstream crypto execution and actual radio driver not available here. Do not equate host syntax with ESP-IDF compilation. Host measured BinaryRecord 224 B, repository 14360 B and push queue 2136 B (16.1 KiB combined), temporary sync candidate 616 B. Actual target allocation/stack pending; no claim exact target memory.

Build using normal card, existing SDK and submodule pin, no writes or live injection:

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Expected summaries, not yet observed on 4.6.6c:

```text
ADVERT_TEST: FINISHED passed=16 failed=0
MESSAGE_TEST: FINISHED passed=15 failed=0
INBOX_TEST: FINISHED passed=15 failed=0
SYNC_TEST: FINISHED passed=20 failed=0
ADVANCED_TEST: FINISHED passed=17 failed=0
SCOPE_TEST: FINISHED passed=10 failed=0
DATA_TEST: FINISHED passed=38 failed=0
STORAGE_TEST: FINISHED passed=32 failed=0
```

Data suite: 22 helper cases and 16 upstream packet-fixture cases in the existing temporary verification task. Two isolated upstream engines and in-memory radio exercise raw/control/complete-packet sends, encrypted scoped/unscoped/direct binary data, max length, wrong key and corrupt MAC, duplicate suppression, no text mutations, raw/control/log framing, route RX counters, pool ownership, one intentional failing fake-radio TX start. Uses shared `queue_data_packet` and validation helpers; not a new live simulator and not the full production BLE/owner path. No real RF or SD from these tests. No test harness files included outside the existing opt-in HardwareVerification source. Actual target compile/run, app handling of binary and raw frames, real physical RF/scopes, throughput, noise-floor support and busy CAD remain pending/deferred. Preserve normal card, no extra physical SD test. After successful target result proceed to 4.6.6d; 4.6.6e and 4.6.6f remain necessary before advertising v14. No GitHub writes or release increment.

### 4.6.6c Fix1 — restore verification entry-point selection

The initial ESP-IDF 6.1.1 build failed before target execution: `esp-idf/hardware/CMakeFiles/__idf_hardware.dir/HardwareVerification.cpp.obj` could not find `core.h`. The fixture belongs exclusively to the alternative Main entry point. Restore `hardware/hardware/CMakeLists.txt` (explicit `hardware.cpp` only) and `main/CMakeLists.txt` (select fixture with the verification build property, preserve storage-write, BLE-restart and live-sync guards). Both files are byte-for-byte identical to the verified published Git blobs `806d91f1b04d0cbabfd5822010e1160bfc20cc1d` and `af9be1a6d88386df3bf8badd5ceea06929cfb631`, respectively. The 4.6.6c overlay omitted these unchanged baseline files; the supplied error indicates a local build-selection mismatch, not a confirmed data-plane defect. No production C++ code or fixture checks changed. CMake script-mode selection tests with mocked IDF registration verify ordinary Main and read-only/write/restart/live fixture modes and rejection of conflicting live options; these are not an ESP-IDF build. Reapply the full files and rerun clean/reconfigure/build using the commands above (or in MeshCoreDataPlane.md). Target verification remains pending; no GitHub write or SDK/storage changes.

## 4.6.6d checkpoint

4.6.6c Fix1 target passed 38/38 DATA and 32/32 general checks (ELF `4c2bf30b5...`), all prior isolated suites passed. 4.6.6d shares the eight-entry semantic queue for unsolicited generic 0x8c and extends binary/text selection with a separate CLI repository. Binary capacity and wire response unchanged. See MeshCoreRemoteCLI.md; new target checks pending.


## 4.6.6f candidate audit

Response 24 reviewed against pinned upstream: TX airtime precedes RX airtime, radio noise-floor zero remains unavailable/default, not measured noise. No native SX1262 calibrated noise/AGC/boosted RX-gain API yet. Per-slot receive signal metadata now survives delayed inbound processing and is cleared on reuse; raw log retains immediate reception metrics. Actual target regression pending. See [MeshCoreProtocolConformance.md](MeshCoreProtocolConformance.md).
