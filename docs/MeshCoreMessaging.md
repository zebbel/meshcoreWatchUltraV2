# MeshCore messaging — milestones 4.6.3–4.6.5

**Current 4.6.5 checkpoint:** incoming private/signed/channel messages are now available via official command 10 and 0x83 notification, selected oldest eligible first and marked synchronized only on observed same-session host submission. Channel/peer resolution prevents misattribution to current watch configuration; read state and retention remain independent. See [MeshCoreSync.md](MeshCoreSync.md) for wire layouts, transaction limits, host evidence and target procedure. The 4.6.4 fixture-free production boot passed and the user published tree `54ef6e40ada8fd6aa63280508534c6e8303fbad3`. Target compilation, all five isolated suites, and the opt-in connected/offline/reconnect Public-channel app test passed. The user confirmed that all three named messages appeared exactly once in the official app. Fixture-free production startup and user GitHub update remain pending; controlled physical RF-to-app and private/signed app synchronization are deferred. See MeshCoreSync.md for evidence and production commands. The 4.6.3 and 4.6.4 sections below are historical.


**Current consolidated 4.6.4 checkpoint:** The basic inbox has been extended with retention, conversation indexing, read/counter operations, revision-aware retrieval and best-effort events. See [MeshCoreInbox.md](MeshCoreInbox.md) for the current API, test gates and v3 settings policy. Phone synchronization remains 4.6.5. The 4.6.3 sections below are preserved as historical implementation and verification evidence. The user published tree `362bea06de6755f2f84c8b48f39314a9a5df7b44`; no final fixture-free 4.6.3 log was supplied.

Status: consolidated 4.6.3 development checkpoint. ESP-IDF 6.1.1 target build, all three hardware fixture suites, live local transmission, phone-controlled private-message retries, ACK expiry and live message reception passed. Fresh simulated host regression passed during cleanup. Final fixture-free production startup and user GitHub update remain pending. Baseline: main tree `a24fbe8fe85ef71948bc63ed2a532863899a19a0` in `zebbel/meshcoreWatchUltraV2`. MeshCore remains pinned at `75b04ef06def54b348400cb1b138afb6749ffd4f`. No upstream modifications, release or GitHub publication by the assistant. The user publishes the verified checkpoint.

## Approved scope and ownership

The user approved 1:A (basic inbox now) and 2:A (phone-owned retries; autonomous watch retries later). NativeEngine extends the sole BaseChatMesh runtime, owned by the existing MeshCore task. No parallel contact/channel database, no second permanent task, no RF forwarding or repeater behavior. The 4.6.2 advertisement, discovery, path cache, SD and authenticated BLE settings remain available. No SDK logging configuration changes. Only the pinned upstream protocol performs packet encryption, decryption, MAC, ACK construction and routing. Narrow input validation and lifetime tracking protect upstream calls.

Supported incoming payloads: advertisements, private text (including upstream signed/room text), channel text, path returns, ACK and ACK multipart. Outgoing text supports ordinary private and channel messages from the smartphone. Other remote operations, including CLI, telemetry, generic requests/responses and channel binary data remain out of scope. An upstream signed/room message records the known room/contact full key and the wire sender prefix; this prefix is not an independently authenticated full sender identity. Unknown peers do not become contacts merely by sending messages. No automatic self advertisement. Valid incoming private messages can generate a response ACK and path return.

## Basic volatile inbox (historical 4.6.3 implementation)

`MeshCoreStorage/include/MeshCoreMessage.h` defines internal owner-only records; `MeshCoreEngine/include/MessageInbox.h` is a fixed 1,000-entry ring constructed with the existing PSRAM Runtime. No dynamic allocation on receipt. For a validated incoming private message, the BaseChatMesh callback stores or recognizes the message before its automatic ACK is constructed. If the record is already present, a valid distinct retry packet can still receive an ACK. Exact packet duplicates follow upstream duplicate handling. Oldest insertion is evicted globally when full, even if unsynchronized; count all evictions and unsynchronized evictions separately. No persistent inbox, no message SD writes, no surviving message IDs after reboot. IDs are monotonic within one boot, not physical slot indexes.

Record fields: complete contact key or boot-stable opaque channel ID, message ID, direction, kind, sender timestamp, local UTC and monotonic receive time, name snapshots, up to 160 bytes of wire text plus NUL, signed sender prefix where present, incoming or outgoing path metadata, RSSI/SNR where available, delivery state, independent companion-synchronized and watch-read flags. Group text retains the exact upstream `sender: text` representation; the sender name is a channel member's claim, not verified per-sender public-key identity. Deduplicate by direction, kind, full conversation identity, sender timestamp, signed sender prefix and complete text; ignore retry attempt and path. Outgoing smartphone messages are already known to the originating app and marked synced/read. Incoming messages start unread/unsynchronized. A retained message can later be evicted; an ACK is not a promise of permanent storage.

Channel identity derives from a boot-random secret, HMAC domain separation and the complete padded channel secret. A renamed or relocated channel with the same PSK preserves its conversation ID during that boot; a changed PSK creates a new conversation. Identical PSKs intentionally share one conversation. The ID does not expose a raw key or provide a reusable offline key verifier. Reboot stability is unnecessary because the entire inbox is volatile. The channel name and sender name are stored as historical snapshots.

The original 4.6.3 plan reserved the full repository interface for 4.6.4: default 24-hour age retention configurable later in the UI; synchronized messages expire independently of local read state, while unsynchronized messages are protected from age expiry until capacity eviction. Expiry, conversation enumeration, retrieval, read and notification-counter operations are not yet implemented. Phone inbox synchronization and waiting pushes belong to 4.6.5. No public watch-originated send API or autonomous retransmission yet.

## Receive validation and path learning

RadioView performs envelope/length validation and allows only the intended protocol types to transmit. The engine validates encrypted payload length/alignment before upstream parsing. It rejects unsupported or malformed decrypted text before the upstream receive handler; padded scratch bounds upstream retry-marker access. Peer matching uses the pinned upstream search/cache, with a matching index map for full-key lookup and reserved/invalid-peer rejection. The mapping assumes the pinned search order and must be regression-tested on upstream changes. Snapshot locking protects native contact/cache updates. Path returns receive an additional bounded pre-decrypt validation using upstream crypto, because the pinned path parser accesses its extra-type byte before validating the full decrypted path length; only supported path/ACK extra data is accepted. This deliberately decrypts path data twice rather than patching upstream. A validated path update stores the native outgoing route and marks the existing contact SD dirty bit and revision; advert observations remain a separate volatile incoming-path cache. Contact last-heard metadata is kept nondecreasing. Invalid or unsafe extreme tuning is refused for outgoing transmission and incoming private/path processing that could schedule an ACK. No invented location/time, no changes to SD formats or 1,800-second batch interval.

## Transmission and delivery tracking

Phone CMD2 accepts plain text, timestamp and attempt byte plus six-byte recipient prefix. Resolve exactly one valid full contact; reject unknown, ambiguous or self prefixes. Reject empty, oversized and embedded-NUL text, zero timestamp, and unsafe tuning. Maximum private text is 160 bytes, reduced to 158 for extended attempts. Channel CMD3 accepts configured slot and ordinary text, nonzero timestamp; sender-name prefix must fit the upstream 160-byte limit, and oversized text is rejected rather than silently truncated. Upstream selects learned direct path when known or flood otherwise; configured scope, hash mode, CAD and multi-ACK settings remain in force. Admission requires packet-pool and tracker capacity, and exactly one valid new outbound packet. No new automatic retries. Local radio result is driven by actual Dispatcher completion/failure hooks, not queue acceptance.

`MessageTracker` has 64 pending private ACK attempts, 32 TX bindings (one per possible packet-pool slot), and 64 best-effort phone confirmations. Track stable message ID and full peer key, not pointers into contacts or inbox. A packet pointer is retained only until Dispatcher reports its terminal result before freeing it. Distinguish queued, locally transmitted, acknowledged, failed and timed-out; channel messages end at local transmission, not remote delivery. Private ACKs may have several attempt tokens for a logical message. Reject active cross-message token collisions; a repeated extended attempt token can refer to the same logical message. Match only a transmitted attempt within its deadline, and verify full peer on authenticated embedded path ACKs. Bare wire ACKs have only upstream's 32-bit token, not proof of remote user identity or read status. A later failed retry does not downgrade acknowledged status. ACK can still confirm an evicted message to its originating session. Confirmation overflow is counted; session changes filter stale confirmations. No fake success on TX failure.

Use pinned companion estimate: flood 500 + 16 * airtime_ms; direct 500 + (6 * airtime_ms + 250) * (hop_count + 1). The phone receives the estimate at enqueue; owner timeout starts after successful physical TX to avoid expiring an unsent packet. CAD/backlog may mean the phone retries earlier than this local timeout. ACK trip duration reported to the phone includes queue delay. The existing final CAD gate remains fail-closed. Maintain bounded packet work scheduling and an independent absolute ACK expiry deadline. The 20 ms service cadence applies only while packet work exists, not while merely waiting for an ACK. SD dirty batches defer during packet work or a pending ACK window so SPI/card access does not consume that receive interval. An explicit radio stop/reconfiguration after the pool is free can still interrupt ACK reception; the pending window expires normally. Actual timing and power use require target verification.

## Companion wire behavior

- CMD2: `[2, text_type=0, attempt, timestamp LE32, contact prefix 6 bytes, text]`; response 6: `[6, flood flag, expected ACK LE32, timeout_ms LE32]`. This is queue admission only.
- CMD3: `[3, text_type=0, channel index, timestamp LE32, text]`; OK means queued, not remote delivery.
- PUSH 0x82: `[0x82, ACK LE32, trip_ms LE32]`, on matching acknowledgement for the originating active companion session.
- PUSH 0x81: `[0x81, full contact public key 32 bytes]` for path updates; normal contact retrieval provides the route.
- CMD10 remains NO_MORE_MESSAGES and 0x83 message-waiting notifications remain deferred until 4.6.5. Received messages are retained in RAM, not yet synchronized to the app.
- Device info advertises `native-v2/4.6.3` as a development capability label, not a firmware release/version increment.

## Local verification performed

GCC C++17 warnings-as-errors and ASan/UBSan: 1,238 assertions passed using production inbox, tracker, validation, PacketPool and companion parser with simulated upstream, crypto/Store and BLE interfaces. The count includes capacity-loop assertions, not 1,238 distinct test cases. A test-harness contact stream expectation was corrected to account for both start/end frames. The separately linked NativeEngine control-flow harness passed 54 assertions, covering queue/ACK transitions, SD safety, invalid inputs, callbacks, path updates and channel send with simulated upstream/radio/time. Engine, companion parser and extracted isolated messaging fixture passed warnings-as-errors syntax checks against simulated interfaces. No actual ESP-IDF build, complete real upstream link, on-air interoperability, full owner-task/whole fixture compilation or real crypto execution in this environment. Historical 4.6.2 host/device verification is documented in MeshCoreEngine.md; not all earlier host harnesses are available to rerun here.

Host layout: MessageRecord 384 bytes, MessageInbox 384,032 bytes, MessageTracker 6,944 bytes (about 382 KiB together). The measured ESP32-S3 runtime allocation and available heap are recorded below; individual record sizes were not reported by the target. A PSRAM allocation failure must prevent normal runtime activation rather than silently losing private messages before ACK. Do not treat host memory estimates as measured ESP32-S3 consumption.

## Target verification (no second physical device needed)

Extract the overlay into the existing published project, preserving its sdkconfig.defaults and data. In the configured ESP-IDF environment:

```powershell
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

The existing temporary verification task now exercises two isolated BaseChatMesh instances in PSRAM, real upstream encrypted packet construction and parsing, production inbox/tracker/validation helpers, independent in-memory radio/packet pools and synthetic test identities. Fifteen checks cover allocation, contact setup, retention before ACK, ACK matching, retry deduplication and tokens, corrupted MAC, flood path return and ACK, learned/reciprocal path, group text, wrong channel key, malformed path validation, 1,000-message eviction, timeout and packet recovery/no real RF. The fixture itself neither uses real RF nor accesses real SD data. It does not execute the entire production NativeEngine in isolation; its tests supplement, not replace, real network and companion integration. Live firmware continues operating independently. Expect, on a normal loaded dataset:

```text
ADVERT_TEST: FINISHED passed=16 failed=0
MESSAGE_TEST: FINISHED passed=15 failed=0
STORAGE_TEST: FINISHED passed=25 failed=0
```

The enclosing storage/general fixture includes the two isolated suites as aggregate checks, not independent storage tests. `ENGINE_TEST` should show `messaging=1`; check new message/eviction/ACK counters, actual PSRAM heap and worker/temporary task stack headroom. Connect the phone and verify the existing configuration, contact/channel retrieval and advertisement commands. If no consenting test peer exists, use only the isolated fixture; no requirement to send real test text to an unrelated network contact or channel. Real peer-to-peer delivery, live smartphone confirmations, signed/room interoperability, concurrency/stress and power behavior remain integration checks. The user-supplied target results and fixture-free production checkpoint procedure follow below.


## Target verification and live integration — 2026-12-01

User-supplied logs `Pasted text(20261201-123634).txt` and `Pasted text(20261201-124034).txt` record the same verification run. App `a24fbe8-dirty`, ELF `42994d0f1...`, compile time Dec 1 2026 12:37:23, ESP-IDF 6.1.1. The target compiled, started with the existing NVS identity, restored 8 contacts and 2 channels from SD, released and powered down SD, configured the existing SX1262 profile, initialized messaging and BLE, and reached runtime readiness at 1.931 s. NimBLE informational GAP/GATT chatter was absent; the user's SDK logging configuration is preserved. The enclosing verification completed at 4.511 s without reported failure, reset or stack overflow.

| Target fixture | Result |
|---|---|
| Signed advertisement verification | 16/16 passed |
| Encrypted messaging verification | 15/15 passed |
| General read-only verification (includes both isolated suites as aggregate checks) | 25/25 passed |

The 15 isolated messaging cases exercised actual upstream cryptography on ESP32-S3, production inbox/tracker/validation helpers, known contacts, zero-hop encrypted text retained before ACK, matching ACK, retry deduplication and separate retry tokens, corrupted ciphertext rejection, flood return path and embedded ACK, reciprocal direct path, configured group text with no ACK, wrong group key, malformed decrypted path length, 1,000-entry full-inbox eviction including unsynchronized messages, timeout and packet recovery. These cases use in-memory radio/temporary identities, not real RF, and do not exercise the entire production NativeEngine receive/companion chain. The real live traffic below is separate evidence.

### Live traffic after verification

Counters are cumulative in the same boot, not independent fixture results. The user's first send test was the Public channel message; the subsequent private-message test produced four local attempts with ACK timeouts. The log does not include message contents or full per-command wire frames. Interpret the unchanged inbox count across the retries and the separate timeout counter as evidence consistent with the intended phone-controlled retry behavior, not proof of remote peer receipt or a specific retransmitted frame.

| Time after boot (s) | Observation | Messages queued / sent | ACK timeouts | Inbox |
|---:|---|---:|---:|---:|
| 195.161 | First channel TX queued | 1 / 0 | 0 | 1 |
| 196.411 | First TX complete; pool recovered | 1 / 1 | 0 | 1 |
| 314.561 | Private message queued | 2 / 1 | 0 | 2 |
| 315.781 | Private TX complete | 2 / 2 | 0 | 2 |
| 322.791 | ACK window expired | 2 / 2 | 1 | 2 |
| 328.541 | Retry completed; no new entry | 3 / 3 | 1 | 2 |
| 334.801 | Second ACK window expired | 3 / 3 | 2 | 2 |
| 341.051 | Real incoming RF message retained | 3 / 3 | 2 | 3 |
| 343.311 | Further retry completed | 4 / 4 | 2 | 3 |
| 350.061 | Third ACK window expired | 4 / 4 | 3 | 3 |
| 355.571 | Fourth private attempt completed | 5 / 5 | 3 | 3 |
| 362.081 | Fourth ACK window expired | 5 / 5 | 4 | 3 |

Final engine snapshot at 365.831 s: initialized=1, adverts=1, messaging=1, dataset revision=8, contacts=10, channels=2, structurally valid RF RX=16, RF duplicates=6, malformed=0, pool free=32/32, high-water=1, exhausted=0, invalid operations=0, blocked TX=0; accepted advertisements=1, cached advert paths=1, discovery drops=0; message RX=1, logical receive duplicates=0, rejected=0, queued=5, sent=5, failed=0, matched ACK=0, ACK timeouts=4, inbox=3/1000, evictions=0, unsynchronized evictions=0, confirmation drops=0. Last BLE summary: 77 commands and 87 responses submitted, 0/0 reported failures. The RF duplicate counter does not identify the origin or prove repeater forwarding. The received message's private/channel type and any actual incoming-message ACK transmission are not established by this log. Neither the accepted-advert counter nor contact-count changes alone identify every contact mutation. A local TX completion is not remote delivery. No live ACK was matched. The dirty contacts bit `0x02` remained set at the end; this short run does not demonstrate a new 4.6.3 SD batch or saved path restoration. The preceding 4.6.2 normal boot showed a successful 1,800-second batch; this boot's nonempty SD load verifies a saved dataset is readable, not exact equality to an earlier contact list.

### Target memory and scheduling measurements

| Measurement | 4.6.3 verification build |
|---|---:|
| Complete PSRAM Runtime | 511,680 bytes |
| Native engine within Runtime | 505,272 bytes |
| Free PSRAM after BLE request | 7,869,204 bytes |
| Free internal RAM after BLE request | 227,175 bytes |
| Largest internal free block after BLE request | 147,456 bytes |
| Worker stack remaining | 12,656 / 16,384 bytes |
| Temporary verification task stack remaining | 19,864 / 24,576 bytes |
| Main stack remaining | 2,016 bytes |

Runtime increased by 391,856 bytes versus 4.6.2 (119,824 bytes). Free internal RAM after BLE request is nearly unchanged from the 4.6.2 extended fixture (227,223 bytes). The temporary fixture is excluded from production; the numbers are target snapshots/high-water marks during this workload, not guarantees under sustained traffic. Automatic light sleep was configured; USB/VBUS was present, PM profiling disabled. Actual battery sleep residency/wake causes and power consumption were not measured. The last reported stack high-water values preceded the later live sends and receive.

## Final cleanup — 2026-12-01

The full 16-file tested development overlay was extracted and checked against its saved working tree. Retain all 13 non-documentation files byte-for-byte, including the opt-in HardwareVerification.cpp, and update the three complete Markdown documents. No source deletions, changes to upstream dependencies, SDK configuration, CMake files, storage schema, production behavior or development capability label. No temporary production verification hooks or test tags were found in the reviewed MeshCore source. Published Main CMake selects the optional verification entry point only when explicitly enabled, and hardware coordinator CMake builds hardware.cpp only. The test-specific fixture remains tracked but not compiled into an ordinary build. No new test infrastructure is delivered.

Fresh cleanup host builds: GCC C++17 `-Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer` compiled the two saved harnesses against the unchanged overlay and simulated interfaces; 1,238 inbox/tracker/validation/packet pool/companion-parser assertions and 54 NativeEngine integration assertions passed, with ASan and UBSan linked and no reported sanitizer failures. The actual unchanged PacketPool.cpp/.h used in the harness have Git blob IDs `0790da198b7303ad8006c7176a2b1614d9bb9a36` and `e0dc428cd3926eb180083a88a5ba4cc7f2cbc9be`. Extracted messaging fixture syntax passed with simulated headers. These are fresh host tests, not reruns of the full historical 4.6.2 host suites. No full ESP-IDF checkout/toolchain is available in the packaging environment; the actual target compilation and cryptographic results above come from the user. Source identity and archive CRC were checked. No GitHub writes, release or firmware version increment.

Remaining integration scope: controlled remote delivery and ACK/phone confirmation, actual ACK/path transmission with a known peer, direct/flood/scoped/multihop interoperability and signed/room text, live receive subtype and app inbox synchronization, path persistence, SD/RF concurrency, fault/queue recovery (including unavailable radio with outstanding packets), busy CAD and actual TX timeouts, sustained traffic, BLE reconnect during pending ACK, battery/light-sleep/IRQ behavior. Real RF fault timing and full-load performance are not established by the logs. 4.6.4 completes message repository retention, conversations, independent read/notification state and retrieval; 4.6.5 adds phone synchronization. The 24-hour age retention is not active yet. Do not mark the overall messaging/headless milestone complete solely on the isolated suite.

### Production startup gate

Extract the consolidated ZIP into the existing repository. Full updated Markdown documents are included; do not apply any historical documentation patch. Preserve sdkconfig.defaults and existing sdkconfig. Do not erase NVS or format SD. Allow the contact dirty batch to complete first if current uncommitted contact changes must be retained. All current message records, including the three entries shown above, are volatile and will be lost on reboot by design.

```powershell
idf.py -D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Expect the same valid NVS identity and loaded contact/channel dataset, normal SX1262 RX, `MeshEngine: Native BaseChatMesh ready (advertisements and messaging)`, LoRa/BLE ready, no ADVERT_TEST/MESSAGE_TEST/STORAGE_TEST/ENGINE_TEST/BLE_TEST fixture output, and a quiet NimBLE host at the user's chosen log level. Confirm phone reconnect and ordinary command/send operation as appropriate. Record the fixture-free boot before user publication. The inbox starts empty; CMD10/message waiting synchronization is deferred, not a production-startup defect. No automated test transmissions at startup. Only the user updates GitHub. Next milestone: 4.6.4.

4.6.4 cleanup note: watchdog-free target rerun completed all four suites. No production code change during cleanup; physical SD retention persistence explicitly deferred. Follow the current fixture-free build instructions in MeshCoreInbox.md. Final production startup and user publication remain pending.


### 4.6.5 cleanup note (2026-12-01)

Target compilation, all five isolated suites, and the opt-in connected/offline/reconnect Public-channel app test passed. The user confirmed that all three named messages appeared exactly once in the official app. Fixture-free production startup and user GitHub update remain pending; controlled physical RF-to-app and private/signed app synchronization are deferred. See MeshCoreSync.md for evidence and production commands. All 16 source/build files retained byte-for-byte from the latest delivered overlays. The optional live-sync fixture stays opt-in; explicitly set MESHCORE_HARDWARE_VERIFICATION, MESHCORE_VERIFY_LIVE_SYNC, MESHCORE_VERIFY_STORAGE_WRITES and MESHCORE_VERIFY_BLE_RESTART OFF and use the normal 1800-second SD interval for production. See the current MeshCoreSync.md and MeshCoreCheckpoint.md rather than older milestone-specific build/status instructions above. No message persistence, upstream changes or GitHub writes.
