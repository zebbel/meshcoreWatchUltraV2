# MeshCore message repository — milestone 4.6.4

**Current 4.6.5 checkpoint:** 4.6.4 production boot accepted and published by user (tree `54ef6e40ada8fd6aa63280508534c6e8303fbad3`, see checkpoint). The existing repository now serves smartphone synchronization; `next_unsynced` chooses the oldest eligible incoming record and `complete_companion_sync_locked` commits the stable ID after successful same-session submission. No message removal solely for phone sync; normal expiry uses original local timestamp, and watch-read/new state is unaffected. Blocked peers/channels remain unsynced and skip until eligible. See [MeshCoreSync.md](MeshCoreSync.md) for official protocol, cache, failure policy, new diagnostics and target checks. Retention persistence round trip remains deferred. Host validation passed. Target compilation, all five isolated suites, and the opt-in connected/offline/reconnect Public-channel app test passed. The user confirmed that all three named messages appeared exactly once in the official app. Fixture-free production startup and user GitHub update remain pending; controlled physical RF-to-app and private/signed app synchronization are deferred. See MeshCoreSync.md for evidence and production commands. Historical 4.6.4 status/counts below are not current expectations.


Status: consolidated 4.6.4 development checkpoint; host regressions, ESP-IDF 6.1.1 build, isolated hardware suites and watchdog-free rerun passed. Live incoming message retention verified in the initial run. Physical SD retention write/reboot verification explicitly deferred by user (only one SD card available). Final fixture-free production startup and user publication remain pending. Repository `zebbel/meshcoreWatchUltraV2`, branch `main`, verified baseline tree `362bea06de6755f2f84c8b48f39314a9a5df7b44`. The user published the 4.6.3 cleanup; its final fixture-free production startup log was not supplied. Upstream MeshCore/Monocypher pins, companion wire commands, NimBLE configuration, radio drivers, task ownership and ordinary Main are unchanged. Only the user updates GitHub. No release or firmware version increment.

## Approved behavior

User approved 1:A (persist retention in existing SD settings, default 24 hours) and 2:B (no manual deletion). Keep 1,000 messages globally in PSRAM, both directions, no SD message files, no surviving history on restart. Age-expire synchronized records regardless of watch-read state; unsynchronized records never age-expire. If capacity is full, evict the globally oldest insertion regardless of synchronization or read state. Acknowledged, failed and timed-out records remain subject to the same retention rules. Pending ACKs still use stable IDs and never point into message storage; missing records after expiry/eviction are safe. No new automatic retransmissions, no new permanent task, phone sync now implemented in 4.6.5 (see MeshCoreSync.md). A received message must still be retained before the upstream ACK is generated.

## Storage and index

`MessageInbox` remains in the single PSRAM Runtime. Fixed 1,000 slots with intrusive 16-bit index links maintain global oldest/latest insertion order and per-conversation order. A compact 1,000-entry conversation index stores identity, latest slot, message count and unread count; names and text are copied from the authoritative message, not duplicated in the index. This supports 1,000 different conversations even at full inbox capacity. An arbitrary eligible slot can expire without moving other records or invalidating stable IDs. Empty conversations disappear without modifying contacts, channels or the separate native path database. Searches are bounded linear scans, not unbounded allocations or a second message database. On the host, `MessageRecord` remains 384 bytes, the full inbox object is 440,232 bytes (about 430 KiB, including index and notices; around 55 KiB overhead compared with the earlier ring). Target ABI and heap/stack headroom must be measured from the real watch log.

Private and signed-direct/room records for the same full peer/room key share a private conversation. Channels use the existing boot-local opaque HMAC ID; the channel flag keeps the two namespaces distinct even if bytes match. Same PSK after rename or slot relocation is the same conversation within this boot; changed PSK is a different conversation. Message names and text retain the historical snapshots, latest conversation name/preview is from its latest retained record. Channel text keeps exact upstream `sender: text`; sender names are claims, not independently authenticated full keys. No secret is exposed. Deduplication remains direction, kind, conversation, sender timestamp, signed-sender prefix and complete text, excluding attempt/path. A retry does not reorder the original logical record or restart its age. Local insertion order, not sender timestamp or wall clock, determines latest activity and capacity eviction.

## Retention and scheduling

`NodeSettings.message_retention_seconds` defaults to 86,400. Allowed range 1–31,536,000 seconds (implementation choice, 365 days maximum); zero is not a disable flag. `settings.bin` v3 appends four little-endian bytes to v2 and uses version byte 3; 119 bytes total. Load v1/v2 without a forced migration; normal dirty settings write uses v3. Existing 1800-second batch and all other formats unchanged; old firmware cannot read v3, so keep a backup if downgrading. See MeshCoreStorage.md. `set_message_retention` uses current owner settings to avoid overwriting unrelated edits. Its result is visible in both storage and inbox operation status. No storage mutation on expiry/read/sync changes.

Each synchronized record has an absolute deadline derived from its original `local_us` plus the current retention interval. Unsynchronized records have no expiration deadline. If companion sync makes an already old record eligible, it is removed on the next owner maintenance pass. Retention changes recompute deadlines against original arrival/send time, not the time of the setting change. Earliest eligible deadline is cached and included in `NativeEngine::deadline_us`; expiration runs before/after existing engine work even with radio unavailable. No new timer or idle poll. A due batch scans at most 1,000 retained records; arbitrary removal updates both linked orders and counts. All deadline arithmetic is monotonic, independent of UTC corrections. Owner scheduling can delay actual expiration until the next pass (e.g. while SD work is in progress). Read/unread does not affect age eligibility. Outgoing phone-originated records are already known to the originating app, so start synchronized/read; incoming records start unsynchronized/unread. The internal `complete_companion_sync_locked(id)` now commits a retained incoming record on observed successful same-session Bluetooth submission. This does not prove phone receipt, persistence or read. The prior `mark_companion_synced_locked` remains an internal repository operation.

## Public API and ownership

`MeshCoreApp.h` declares:

```cpp
MessageInboxStatus get_inbox_status();
bool get_conversation(size_t index, uint32_t revision, ConversationInfo &out);
bool get_message(uint64_t message_id, MessageInfo &out);
bool get_messages(const ConversationId &conversation, uint64_t before_id,
                  MessageInfo *out, size_t capacity, uint32_t revision, size_t &written);
esp_err_t mark_message_read(uint64_t message_id);
esp_err_t mark_conversation_read(const ConversationId &conversation);
esp_err_t reset_new_message_counter();
esp_err_t set_message_retention(uint32_t seconds);
```

All getters take the existing task-context snapshot mutex and return caller-owned copies. `MessageInfo` deliberately excludes internal attempt state. `ConversationInfo` provides identity, name, latest message ID, local UTC/monotonic activity, text preview, direction/delivery state, message and unread counts. Conversation enumeration is newest latest insertion first. `get_messages` returns newest-first pages, maximum 16 copies per call; `before_id=0` starts at newest and nonzero means strictly older than that numeric ID, even when the cursor itself was evicted. A bool result distinguishes a stale/invalid query from a successful empty page (`written=0`). A stale collection revision returns false; retry with a new snapshot. `get_message` is a stable-ID lookup independent of revision and returns false if absent. IDs and opaque channel identifiers are valid only in the current boot. Use persistent or PSRAM caller buffers for large pages, not large arrays on Main's small stack. Readiness is false before loaded runtime readiness. No public pointer, private key or channel secret is returned.

Mutations run in the existing copied 16-command FIFO with at most four commands per owner pass. `ESP_OK` means accepted, not completed; query `MessageInboxStatus.operation_revision`, `last_operation` and `operation_result`. These latest-result fields are not per-client correlation. Invalid ID zero/range is rejected immediately; missing message/conversation is reported on execution. `mark_conversation_read` marks all currently retained records in that conversation at execution time. Reset affects only the global new-message count, not unread flags or sync. The counter increments for newly retained incoming messages, saturates at UINT32_MAX and is not decremented by eviction/expiry; it counts incoming events since reset, not current inbox occupancy. Unread and unsynced counts describe retained records. Revision changes on visible data/preference/delivery changes; event-drop and operation diagnostics are independent. Delivery callbacks, group/peer receive, TX queue/completion and expiry all use the same snapshot lock; peer/ACK callbacks already execute under the native contact mutation lock and do not recursively acquire it. No hardware I/O or EventBus publication is introduced under the lock.

## Events

`events::MessageReceived` now carries a 64-bit stable ID, matching the inbox. `events::MessageInboxChanged` carries its 32-bit revision. Incoming IDs are staged in a bounded 16-entry queue and published by the owner after protocol processing outside the lock. A change event coalesces all visible revisions within an owner pass. Both are best-effort; counters in `get_inbox_status` expose staging or EventBus rejection. A rejected event does not remove a record. Consumers use getters/revisions to recover; a previously announced record can already be evicted. No extra notification task, UI code or synthetic events in production. See EVENTBUS.md.

## Verification evidence (host, not actual target)

All host harnesses are temporary, outside the delivery ZIP. GCC C++17 `-Wall -Wextra -Werror` with address/undefined-behavior sanitizers:

- 1,238 existing inbox, tracker, validation, packet pool and companion-parser assertions passed, using actual production helpers and simulated upstream/transport.
- 99 simulated NativeEngine control-flow assertions passed, including retention while RF unavailable, copy APIs and late sync expiry; fake upstream encryption/radio, not actual RF timing or cryptography.
- The 15 new isolated repository fixture cases passed on host with the exact production inbox and simulated allocation/logging.
- 37 actual Store serializer assertions passed with temporary host files and simulated SD, including v1/v2 compatibility, v3 exact bytes and reload, validation and dirty-batch behavior.
- 66 synchronous owner/public API/event assertions passed against actual owner dispatch, engine, Store and coordinator, with simulated scheduler/mutex/radio/BLE/event delivery. Tests queue acceptance/full, read/reset/retention commands, lookup/revision, notification publication outside lock, dropped-event recovery. Not a real RTOS concurrency proof.
- Owner/coordinator and full optional fixture syntax checked against interface stubs, including storage-write and BLE-restart branches. Event variant satisfies the existing fixed-size/trivially-copyable assertions. Actual ESP-IDF toolchain unavailable in packaging environment.

## Watch verification

Extract the full source overlay into the existing checkout at `362bea06`. Preserve local SDK options and NVS identity. No deletion required. No test harnesses or SDK settings included. Use normal SD for the read-only run (normal background persistence still operates). Read-only fixture does not inject synthetic records into the live inbox or write a shorter retention. The existing 24 KiB temporary verification task also runs the new isolated PSRAM repository cases; it frees its allocation and deletes itself. The 16 advertisement and 15 genuine encrypted messaging cases are retained. The new 15-case repository fixture verifies default retention/no deadline, incoming ID/counter, duplicate suppression, private/channel separation, signed/direct grouping, cursor/revision, independent read/sync/reset, exact monotonic boundary, unsynced retention, late sync, latest-summary fallback, full 1,000-conversation eviction and bulk expiry. Public readiness and invalid-argument guards are checked in the enclosing fixture. Live summary logs expose counts, revision, expiration and event drops, never message text or secrets.

```powershell
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Expected on a normally loaded, non-marker dataset (also observed in the successful target rerun):

```text
ADVERT_TEST: FINISHED passed=16 failed=0
MESSAGE_TEST: FINISHED passed=15 failed=0
INBOX_TEST: FINISHED passed=15 failed=0
STORAGE_TEST: FINISHED passed=28 failed=0
```

The enclosing general suite counts the isolated suites as aggregate checks, not independent additional crypto cases. Check PSRAM/internal heap/stack, live advertisements, phone reconnect and local channel/private sends, live received-message count/new counter and zero ownership/response errors. No target phone sync yet; new incoming records remain unsynchronized. Actual remote ACK, controlled RF, stress/concurrency/power and wake/sleep checks remain open integration tests.

### Optional retention persistence test (disposable card only)

Deferred by the user for 4.6.4 acceptance: no disposable card is available. Do not execute this write fixture on the normal card. When a disposable card becomes available for later verification, use a fresh disposable FAT SD card with default dataset. Back up your normal SD and remove it; do not erase NVS. Do not reuse a previous `MC44-Verification` dataset. The write fixture checks default contact/channel configuration, sets its historical marker, calls `set_message_retention(3600)` via the public command, exercises contact/channel edits, and waits for one batch at a 15-second interval. Disconnect the phone during this fixture to avoid concurrent data edits.

```powershell
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_STORAGE_WRITES=ON -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=15 reconfigure
idf.py build
idf.py flash monitor
```

Expect the retention command PASS, `retention=3600`, first dirty deadline preserved, `Batch saved; dirty=0x00`, final `failed=0`. Reset with the same card and verify the same NVS public identity and restored retention 3600, fixture contact and channel; inbox empty on restart unless new RF traffic arrives. The actual elapsed deadline simulation is already covered by the isolated fixture; do not wait 24 hours to run this test. Write-enabled verification never belongs on the normal card.

### Final cleanup gate (after successful target tests)

Return the normal card; do not use fixture data in normal operation. Preserve any pending SD changes before restart, knowing messages are volatile. Reset all verification flags OFF and interval 1800 explicitly; build/flash/monitor as usual. Expect normal BaseChatMesh messaging, SD dataset load and BLE startup, no INBOX_TEST/MESSAGE_TEST/ADVERT_TEST/STORAGE_TEST fixture output. Read-only target verification and cleanup are complete. Final fixture-free production startup and user publication are still required; SD retention write/reboot verification remains deferred. 4.6.5 will implement smartphone message waiting and synchronization against these stable IDs. No manual delete or watch UI in this milestone.

## Initial target verification and fixture scheduling correction (2026-12-01)

ESP-IDF 6.1.1, application `362bea0-dirty`, ELF `95d61bce8...`, compiled 14:16:48. All read-only suites completed: advertisements 16/16, encrypted messages 15/15, repository 15/15 and enclosing general suite 28/28. The previous CMake entry-point selection was restored using the separate build-fix ZIP. Eight contacts and two channels loaded with dirty=0x00; retention=86400; live engine started with the full 32-slot packet pool. Runtime allocation 568960 B (57280 B above 4.6.3), engine 561456 B, free PSRAM after BLE request 7811860 B, internal free 226615 B. Temporary verification stack remaining 19964 B; owner 12800 B; Main 1664 B. One real received message populated one conversation with unread=1, unsynced=1, new=1, no expiry deadline and no reported event publication drops. The log does not establish subscriber callback delivery or actual v3 settings persistence.

At 7033 ms the task watchdog reported IDLE1 starvation while VerifyIdentity was running `MessageInbox::retain` from the 1000-distinct-conversation stress loop. All checks subsequently completed, with no reboot in the supplied log. The loop performs many bounded PSRAM scans back-to-back without blocking. This is a fixture scheduling problem, not evidence of a single insertion hanging; production worst-case latency and lock contention still require stress measurements. The correction inserts `vTaskDelay(2)` after every 16 insertions in both isolated capacity loops (messaging and inbox). Two ticks provide an idle scheduling opportunity; no delay is introduced under the live owner lock, and neither the watchdog configuration nor the production repository code is modified.

Fresh host check of the actual corrected `verify_inbox()` body and production MessageInbox using simulated allocation/logging/delay and minimal SDK configuration headers: all 15 checks passed with GCC C++17 `-Wall -Wextra -Werror`, ASan and UBSan; 62 two-tick delays observed. This does not verify actual FreeRTOS scheduling, the complete firmware build or the encrypted fixture. Repeat the read-only verification above and require all four suite totals plus no watchdog warning. The disposable-card v3 persistence test and fixture-free production regression remain pending.

## 4.6.4 watchdog-free rerun and consolidated cleanup (2026-12-01)

User log `Pasted text(20261201-132213).txt`: ESP-IDF 6.1.1, application `362bea0-dirty`, ELF `7df03f681...`. ADVERT 16/16, MESSAGE 15/15, INBOX 15/15 and enclosing general 28/28 all passed, finishing at 10413 ms; no task-watchdog warning, panic or reboot observed in the supplied log. The general suite includes the isolated suite results as aggregate checks. Both 1000-record fixture bursts now block for two ticks every 16 insertions. BLE authentication and command processing proceeded during these bursts. No production changes were made to address the fixture warning. Eight contacts and two channels loaded with dirty=0x00; retention 86400 seconds, inbox initially empty, no expiry deadline. Runtime PSRAM 568960 B (57280 B above 4.6.3), engine PSRAM 561456 B; post-BLE-request free internal RAM 226615 B, largest 147456 B, free PSRAM 7811860 B. Owner stack free 12800 B, temporary verification stack free 19960 B, Main free 1664 B. Main stack margin and actual worst-case live inbox latency remain open stress checks. The earlier ELF `95d61bce8...` supplied live incoming-message evidence (count=1, conversations=1, unread=1, unsynced=1, new=1, no eligible expiry, drops=0/0); the watchdog-free rerun did not itself demonstrate new live message reception.

The user explicitly deferred the physical SD retention persistence test because only one SD card is available. No disposable-card write/reboot test was performed and no modification to the normal dataset is requested. The actual Store serializer passes the host v1/v2/v3 and retention round-trip tests; this is not physical SD persistence evidence. The target read-only dataset load and configured retention default were observed. Actual v3 write/reload, subscriber callback delivery, live stress/lock latency, controlled RF peer/ACK and power tests remain open. No change to the agreed 4.6.5 synchronization scope.

Cleanup combined the original 20-file source overlay, the two restored published CMake files and the three-file watchdog correction (overlapping files replaced). Final 22-file ZIP contains 16 source/build files and six full Markdown files. All 16 non-documentation files match the corresponding latest input archive bytes; no additional production or fixture code changes during cleanup. CMake blob hashes checked against the published baseline: hardware coordinator `806d91f1b04d0cbabfd5822010e1160bfc20cc1d`, alternative Main `0be2f4706f5a155b00c77d2195415c3bf12fa38c`. Main alone selects the optional verification entry point. Fresh GCC C++17 warnings-as-errors builds and ASan/UBSan runs: 1238 existing inbox/companion/pool assertions, 99 simulated engine assertions, 37 actual Store host serializer assertions, 66 synchronous owner/API/event assertions and 15 extracted corrected repository checks (62 simulated delay calls). All passed, without sanitizer reports. Full optional fixture syntax checked against interface stubs with write/restart flags both off and both on. Host interfaces simulate hardware, upstream crypto, scheduler and transport; no new ESP-IDF build or real RF testing in cleanup. Previous full historical suites were not independently rebuilt. No host files, patches, SDK changes, upstream changes, GitHub writes or release increment in the ZIP. Existing four historical general docs untouched; current checkpoint addendum supersedes older milestone status.

Final production gate: use the normal SD card, preserve any pending configuration/contact changes before restart if needed, and keep in mind all message history is volatile. Extract the consolidated cleanup ZIP, explicitly reset all verification flags OFF, use the normal 1800-second SD interval, and clean/reconfigure/build/flash/monitor. No disposable-card test required for this checkpoint. Check fixture-free normal startup, loaded identity/dataset and LoRa/BLE readiness. User alone publishes to GitHub. Next milestone is 4.6.5 phone synchronization.

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```


### 4.6.5 cleanup note (2026-12-01)

Target compilation, all five isolated suites, and the opt-in connected/offline/reconnect Public-channel app test passed. The user confirmed that all three named messages appeared exactly once in the official app. Fixture-free production startup and user GitHub update remain pending; controlled physical RF-to-app and private/signed app synchronization are deferred. See MeshCoreSync.md for evidence and production commands. All 16 source/build files retained byte-for-byte from the latest delivered overlays. The optional live-sync fixture stays opt-in; explicitly set MESHCORE_HARDWARE_VERIFICATION, MESHCORE_VERIFY_LIVE_SYNC, MESHCORE_VERIFY_STORAGE_WRITES and MESHCORE_VERIFY_BLE_RESTART OFF and use the normal 1800-second SD interval for production. See the current MeshCoreSync.md and MeshCoreCheckpoint.md rather than older milestone-specific build/status instructions above. No message persistence, upstream changes or GitHub writes.
