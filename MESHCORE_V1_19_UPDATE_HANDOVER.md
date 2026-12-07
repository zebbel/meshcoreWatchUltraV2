# MeshCoreWatch Ultra V2 — Stage 10: MeshCore v1.19.0 update

**Handover date:** 2026-12-06  
**Status (2026-12-07):** Stage 10.1 passed all 11 user target checks and is user-published at `4efa380cb269722871535164c6a6d22a2d25b6b5`. Stage 10.2 source overlay implemented and host checks passed; native build/watch acceptance and publication pending.  
**Repository:** [zebbel/meshcoreWatchUltraV2](https://github.com/zebbel/meshcoreWatchUltraV2), branch `main`  
**Release/publication:** Not authorized.

## 1. Baseline and objective

Update the native MeshCore dependency and integrate applicable reliability/security fixes without regressing the existing watch firmware.

| Item | Recorded revision |
|---|---|
| Pre-update watch production commit | `b4007151` (historical previous assessment) |
| Stage 10.2 starting GitHub baseline | `4efa380cb269722871535164c6a6d22a2d25b6b5` (verified HEAD after user publication of 10.1) |
| Previous MeshCore pin | `75b04ef06def54b348400cb1b138afb6749ffd4f` |
| Current MeshCore gitlink | `a2921870ce519bc05db29e1a8aa6d717ba19624c` (verified at Stage 10.2 baseline) |
| Target MeshCore release | `companion-v1.19.0`, reported released 2026-12-03 |
| Target commit | `a2921870ce519bc05db29e1a8aa6d717ba19624c` |
| Upstream commits since pin | 293 (previous assessment) |
| Companion protocol | v14 before and after upgrade |
| Hardware | LilyGO T-Watch Ultra, ESP32-S3, SX1262 |
| SDK / UI | ESP-IDF 6.1.1 / LVGL 9.5.0 / EEZ without Flow |

- [Upstream comparison](https://github.com/meshcore-dev/MeshCore/compare/75b04ef06def54b348400cb1b138afb6749ffd4f...companion-v1.19.0)
- [Release notes](https://blog.meshcore.io/2026/12/03/release-1-19-0)
- Dependency path: `third_party/MeshCore` (Git submodule).

The watch compiles selected upstream protocol sources, including `BaseChatMesh.cpp` through `MeshCorePort/CMakeLists.txt`. It owns its native ESP-IDF hardware drivers, BLE companion, storage, GPSService and EEZ/LVGL interface. It is a companion node, not a repeater. An upstream submodule update alone does not import changes to upstream hardware drivers or companion application code.

## 2. Current acceptance baseline

The user confirmed all Stage 9.6 functional checks passed and subsequently confirmed GitHub was updated. Older repository documentation may still describe native acceptance as pending; reconcile with current HEAD and actual user test results.

- Firmware builds and starts normally.
- MeshCore send/receive, contact loading and Bluetooth reconnect work.
- Wrist, touchscreen and normal BOOT button functionality work.
- Battery-only startup and graceful shutdown work.
- USB and standalone charger detection and shutdown protection work.
- Temporary `PowerDiag` reports are no longer generated.

Preserve 100 Hz tick rate, two idle ticks (20 ms), 80–240 MHz DFS, accepted SDK IRAM fast path, guarded automatic light sleep, PMU safety, eligible BLE interval request of 60–90 ms and both BHI260AP FIFO interrupts. Preserve identity, storage schemas/data, Bluetooth bonds, existing radio behavior and user-owned EEZ screens/application. Do not revive retired diagnostic infrastructure. Stage 9.3.2 was skipped and 9.5 removed; electrical consumption/runtime measurements are not required.

## 3. Stage 10 roadmap

The user authorized Stage 10.1 and Stage 10.2 in this development chat, with complete changed/new files delivered in ZIP for local build and watch testing. The user publishes each accepted stage; subsequent stages remain proposals until agreed. Stage 10.7 is required to close the selected scope.

| Stage | Objective | Priority | Status |
|---|---|---|---|
| 10.1 | Update submodule and align native peer-search mapping | High | 11/11 target checks passed; user-published `4efa380c` |
| 10.2 | Validate text security, ACK routing and CLI reply buffers | High | Source implemented; host checks passed; target acceptance pending |
| 10.3 | Native SX1262 CRC-presence verification | High | Proposed |
| 10.4 | New GPS CLI functionality | Medium | Proposed |
| 10.5 | Fractional timezone and custom BLE name | Medium | Proposed |
| 10.6 | Evaluate telemetry subscriptions | Optional | Proposed |
| 10.7 | Regression and documentation | Required | Proposed |

### 10.1 — Dependency and peer mapping

- Verify current HEAD, gitlinks, exact target tag/commit and source diff before edits. Do not blindly update or use `git submodule update --remote`.
- [PR #3639](https://github.com/meshcore-dev/MeshCore/pull/3639): upstream excludes empty contact slots with all-zero public keys from peer searches.
- `EngineReceive.cpp` independently mirrors upstream search ordering for native authorization. Adapt `NativeEngine::Chat::searchPeersByHash()` and associated mapping so the ordered candidates exactly match upstream, including empty slots and matching hash prefixes. Otherwise valid messages or anonymous responses may be rejected or attributed to incorrect metadata.
- Review all compiled upstream files, adapter interfaces and call sites. Verify bounds, candidate ordering, identity and authorization; test empty slots, valid contacts, colliding prefixes and anonymous responses. Do not weaken authorization.
- Update the gitlink and relevant documented pins together. Leave unrelated dependencies unchanged. Report the exact local commands required to reproduce the gitlink change if delivering a source ZIP; ZIP extraction cannot update Git index entries.

### 10.2 — Inherited fixes and native compatibility

- [PR #3903](https://github.com/meshcore-dev/MeshCore/pull/3903): ACK flood-path retry now checks original routing before header mutation. Expected to be inherited via `BaseChatMesh`; test direct-route/flood-return scenarios and retry/delivery state.
- Upstream UTF-8 and padding validation: compare native frame validation and ensure malformed text is rejected while valid German characters, emoji, multiline and signed messages and retransmissions remain compatible.
- [PR #3807](https://github.com/meshcore-dev/MeshCore/pull/3807): upstream CLI reply workspace increases from 166 to 169 bytes. Inspect native callers and buffer assumptions; test maximum-length replies and termination.
- Previous review found native contact-name termination, short channel-frame validation and signed TX power already protected. Recheck rather than duplicate fixes.
- Companion protocol remains v14 according to previous review. Verify actual frame/command compatibility; no wholesale rewrite.

### 10.3 — Native LoRa CRC protection

- [PR #3739](https://github.com/meshcore-dev/MeshCore/pull/3739): reject received LoRa packets whose header indicates no payload CRC.
- Native SX1262 currently enables CRC and checks CRC-error IRQ, but prior review found no explicit check that received packets contain CRC. Review `hardware/SX1262/SX1262.cpp`, native radio adapter and error reporting.
- Implement the equivalent native protection using verified SX1262 behavior, not RadioLib code. Test valid CRC, invalid CRC and absent CRC; verify rejected frames never reach the protocol engine and normal RX/TX continues. Exact register/API approach remains to be verified before implementation.

### 10.4–10.6 — Optional follow-on scope

- GPS: existing GPSService already supports periodic/continuous acquisition, on-demand requests, cached position/age and 120 s acquisition timeout. Compare upstream position/time guards and CLI semantics (`gps once`, `gps fix`, `gps period`, `gps sync`, location management). Extend native service rather than import Arduino drivers. Movement-triggered telemetry push is new; do not enable automatic RF transmissions without agreement.
- Fractional timezone: native DevicePreferences stores integer offsets in NVS. A new representation needs backward-compatible migration and CLI changes; preserve existing preferences.
- Custom BLE name: consider `get ble.name` / `set ble.name MyWatch` with compatible persistence and existing BLE timing/bonds. Optional buzzer CLI could be adapted to vibration only if agreed.
- Telemetry subscriptions: evaluate client compatibility with repeater/server telemetry push; not inherited by native telemetry. No implementation until scope agreed.

### Explicitly out of scope unless separately requested

Companion UI refactoring, e-ink changes, joystick locking, Wi-Fi/mDNS discovery, new board variants, RadioLib upgrades, ADC multiplier, CC310 crypto mutex changes, repeater routing restrictions and repeater-side read-only password implementation. Client compatibility with read-only repeater access may need testing. Do not replace Stage 9 power management.

## 4. Stage 10.7 — Acceptance checklist

Record each check as Passed, Failed, Not run or Deferred, with evidence. Host checks are not proof of hardware behavior.

- [ ] Normal `idf.py build` and target startup; no unexpected dependency or configuration changes.
- [ ] Peer mapping/authorization, empty slots, hash collisions and anonymous response regression.
- [ ] Private and channel message send/receive, ACK retry and delivery behavior.
- [ ] Valid multilingual text, malformed UTF-8/padding, short frames and CLI boundary cases.
- [ ] Valid/invalid/absent LoRa CRC cases on appropriate test setup.
- [ ] BLE v14 contact list, messaging, disconnect/reconnect; USB disconnected operation.
- [ ] Existing stored identity, contacts, channels, settings and bonds preserved.
- [ ] Wrist, touch and buttons; display sleep/wake and accepted BLE timing/light-sleep configuration.
- [ ] Battery-only cold startup, graceful shutdown, USB/wall charger detection and shutdown veto.
- [ ] No retired PowerDiag reports or obsolete diagnostics reinstated.
- [ ] Optional feature tests only for approved features actually implemented.
- [ ] Update documentation, pin, roadmap and this handover; report limitations and remaining risks.

## 5. Development rules and repository references

Read current [README](README.md), [development guide](docs/DEVELOPMENT.md), [roadmap](docs/ROADMAP.md), [architecture](docs/ARCHITECTURE.md), [tasks](docs/TASKS.md), [MeshCore reference](docs/meshcore/README.md), [hardware reference](docs/hardware/README.md), [validation](docs/history/Validation.md) and [WatchUI specification](docs/WATCH_UI_STAGE8.md) as relevant. Current source and explicitly approved decisions supersede stale notes.

- Agree significant technical choices and scope before implementation. Keep `main/main.cpp` layer-only and preserve component ownership, bounded queues and public APIs.
- Use existing sdkconfig, dependencies.lock, partitions and pinned dependencies. Normal ESP-IDF build: `idf.py build`; target flash/monitor: `idf.py flash monitor`. Do not erase NVS or format SD for routine builds.
- Keep user-owned EEZ exports and application logic unchanged unless explicitly requested. Do not add permanent test tasks or alternate production build modes.
- Deliver complete changed/new repository-relative files in ZIP, with a working download link, exact local deletion/migration steps and explicit gitlink instructions. Do not overwrite unrelated user work.
- Never commit, push, merge, open PRs, publish or release without explicit user authorization. Increment application version when preparing an authorized release only.
- Record completed changes, build/test results and blockers. Do not claim tests were run if they were not.

## 6. Resume in a new chat

Suggested opening prompt:

> Read `MESHCORE_V1_19_UPDATE_HANDOVER.md` in `zebbel/meshcoreWatchUltraV2` on `main`. Verify the current repository baseline and exact upstream target. Continue Stage 10 from the recorded status. Preserve Stage 9.6 functionality and all existing development rules. Do not publish without my explicit instruction.

After each increment, update this document with exact baseline/target commits, approved scope, changed files, actual test results, unresolved issues and the next step. Keep proposal, implementation, target acceptance and publication separate.

## 7. Evidence and limitations

This handover originated from the previous source-level assessment and Stage 9.6 user-confirmed results. Sections 8 and 9 record later independently checked revisions, actual implementation, host checks, user target tests and publication. Historical limitations below describe their respective increments; do not treat historical pending states as current. Always verify current HEAD before continuing.


## 8. Stage 10.1 implementation record — 2026-12-07

Verified GitHub HEAD `916d4b34b30eae84d0b20bb3dabc68c55cb4fade`; its gitlink remains `75b04ef06def54b348400cb1b138afb6749ffd4f`. Uploaded EngineReceive.cpp Git blob matches HEAD (`684f38c6d13517ca62ce5f24f1f764f61b7ccbd1`). Upstream comparison confirmed 293 commits and target tag `companion-v1.19.0` identical to `a2921870ce519bc05db29e1a8aa6d717ba19624c`.

Changed `meshcore/MeshCoreEngine/EngineReceive.cpp`: use upstream `ContactInfo::isEmptySlot()` when mirroring ordered peer candidates. Preserve populated transient slots, permanent and self-key authorization, ordering and cap. Clear authorization metadata and return zero on candidate count mismatch. `docs/DEVELOPMENT.md` records intended new dependency pin. No data schema, SDK, UI, power or application version changes. No files to delete. Source comparison of BaseChatMesh, Dispatcher header and Identity changes found additive virtual hooks, a diagnostic flag and platform-specific crypto fix; UTF-8 header is header-only. Full compilation/API audit is not complete. Stage 10.2–10.7 remain pending.

Focused C++17 host check compiled the actual modified search function with modeled owner/upstream APIs and UBSan: passed empty slots, zero-prefix and collisions, transient authorization, self exclusion, reset, candidate limit and count mismatch. This is not a full native engine or RF test. No ESP-IDF toolchain or direct Git network access in assistant environment; no actual new submodule checkout or full build performed.

### Install and verify locally

Extract the Stage 10.1 overlay at the project root. Use the existing Git checkout, not the uploaded source archive. First inspect root status and submodule cleanliness, including ignored files. Stop if unexpected local modifications or conflicts exist; preserve user work. Then run the following in a PowerShell ESP-IDF terminal, from project root, stopping on any command failure:

```powershell
git status --short
git ls-files --stage -- third_party/MeshCore
git -C third_party/MeshCore status --short --untracked-files=all --ignored=matching
git -C third_party/MeshCore fetch origin refs/tags/companion-v1.19.0
git -C third_party/MeshCore rev-parse 'FETCH_HEAD^{commit}'
```

The last output must be `a2921870ce519bc05db29e1a8aa6d717ba19624c`. Only if clean and verified, continue:

```powershell
git -C third_party/MeshCore checkout --detach a2921870ce519bc05db29e1a8aa6d717ba19624c
git add -- third_party/MeshCore
git ls-files --stage -- third_party/MeshCore
idf.py reconfigure
idf.py build
idf.py flash monitor
```

Staging the gitlink is necessary because EnsureSubmodules.cmake follows the Git index. Verify mode 160000 and exact new SHA in the index before building. No commit/push is required for testing. Do not erase NVS or format SD. Check ordinary startup, BLE reconnect/contact list, private/channel messaging in both directions, delivery/ACK, and anonymous response if test peer available; confirm existing power/display and shutdown behavior. Send actual build errors or target results. The assistant does not publish; user updates GitHub after stage acceptance. If rollback is needed and the submodule is clean, checkout the previous exact SHA, stage the old gitlink and restore only the three overlay files from the original baseline after preserving any edits. Do not reset unrelated work.

### Stage 10.1 target acceptance and publication

On 7 December 2026 the user reported all 11 checks passed: native build, normal startup, smartphone BLE connection, contact list, private TX/RX, channel TX/RX, ACKs, BLE reconnect, display sleep/wake, and normal battery/USB operation. User subsequently updated GitHub. Verified published commit `4efa380cb269722871535164c6a6d22a2d25b6b5` (`updated meshCore source to 1.19`) and gitlink `a2921870ce519bc05db29e1a8aa6d717ba19624c`. Specialized peer/anonymous RF and flood-return tests are not separately evidenced by these general checks.

## 9. Stage 10.2 implementation record — 2026-12-07

Baseline: `4efa380cb269722871535164c6a6d22a2d25b6b5`; MeshCore tag `companion-v1.19.0`, target `a2921870ce519bc05db29e1a8aa6d717ba19624c`. Read-only GitHub source/tree verification; original archive plus Stage 10.1 overlay used as local source. Git blob hashes of all edited source files and the handover match this baseline; the messaging documentation matches after CRLF-to-LF normalization. The target `MyMesh.h` explicitly defines `FIRMWARE_VER_CODE 14` and `FIRMWARE_VERSION "v1.19.0"`.

### Findings and completed changes

- Upstream `BaseChatMesh::onPeerDataRecv()` applies UTF-8/padding validation to private text; its group-text callback checks short frames/type but does not apply the new UTF-8/padding validator. `MessageValidation.h` now validates bounded UTF-8 scalar values (including rejecting overlong, surrogate and out-of-range sequences), permitted controls and zero padding. Private traffic accepts upstream's optional attempt byte 4–254 immediately after the first NUL; group text only accepts zero padding. Full-block text without in-band NUL is retained. `EngineReceive.cpp` and `EngineData.cpp` gate upstream callbacks, including null checks. Existing 160-byte ordinary text and signed metadata limits remain. Existing zeroed tail and peer authorization remain intact.
- `EngineMessaging.cpp` rejects invalid outgoing text, invalid channel sender-name UTF-8 and attempt 255 (upstream rejects that padding). The application mailbox remains asynchronous; invalid text reaching the owner fails instead of reaching RF. The stricter scalar checks and channel padding policy are deliberate native safety improvements; malformed legacy traffic that previously passed may now be rejected. Valid text is not normalized or truncated.
- Upstream ACK order fix [#3903](https://github.com/meshcore-dev/MeshCore/pull/3903) confirmed in the exact target: route check and return-path retry precede `markDoNotRetransmit()`. Native `onAckRecv()` already delegates to upstream after entering the existing mutation scope; native token tracking unchanged. No duplicate ACK retry implementation. Target RF direct-route/flood-return exercise still pending.
- Upstream `BaseChatMesh` CLI workspace is 169 bytes (5 metadata + 3 prefix + 160 text + NUL). `EngineMessaging.cpp` bounds native reply formatting to 161 or 164 including NUL depending on reflection; malformed generated text is replaced with a safe error, preserving reflected prefix. Existing permission checks and remote command restrictions remain. `CompanionData.h`, `CliPacket.h`, `CliRepository.h`, `MessageSyncFrame.h` preserve up to 163 received CLI_DATA bytes, 160 for CLI_COMMAND and outgoing sendCommandData; no changes to ordinary messages, command IDs, frame layouts or ring capacity. The 3-byte addition is boot-local only. `EngineInternal.h` asserts encrypted full reply fits the existing packet payload. A full CLI_DATA reply encodes to 179 bytes in v14 (176 in legacy response format); existing MTU limits remain in force. No new CLI functionality.
- `docs/meshcore/Messaging.md` documents the current behavior. No dependency, storage schema, user EEZ/application, radio, power, BLE timing or version change. No files to delete or submodule commands required. The next increment remains 10.3 only after user target acceptance/publication of 10.2.

### Actual host verification

C++17 with `-Wall -Wextra -Werror -fsanitize=address,undefined` on actual native validation, CLI formatter, CLI repository, companion frame encoder/device-info and ACK tracker/inbox headers. Only `esp_err` constants stubbed; no ESP-IDF hardware execution. Passed 131 deterministic assertions: 84 text/padding (German/emoji, multiline, exact blocks, 160/163/164 limits, invalid encodings, NUL/padding, signed offsets, attempts); 33 CLI/v14 (prefix reflection, restricted reboot, bounded formatter sentinels, complete 163-byte reply in repository and both response formats, short output capacity, 160-byte command limit, device-info 14); 14 ACK tracker (pre-terminal, unmatched token/wrong peer, retry, acknowledgment, duplicate and confirmation). Also passed 50,000 seeded randomized bounded-input cases under ASan/UBSan. Temporary host harness is not delivered as firmware/test infrastructure. Full native callback compilation, RF, malformed encrypted-frame rejection on target, physical return-path retry and smartphone app handling of full CLI replies remain unverified. Source comparison confirms upstream ACK implementation and protocol version, not physical behavior.

### Install and target acceptance

Extract the Stage 10.2 ZIP in the existing project root based on `4efa380c`; verify gitlink already equals `a2921870ce519bc05db29e1a8aa6d717ba19624c`. Do not replace SDK config or update another submodule. No source deletions. Use normal `idf.py build` and `idf.py flash monitor`; no erase/NVS reset/SD format. Test and report actual pass/fail/not run:

1. Native build, boot, BLE reconnect and contact list; normal battery/USB and display wake/sleep.
2. Private and channel ASCII, German umlauts, emoji and multiline send/receive in both directions. Signed-message reception if suitable peer available; ordinary text length limits remain 160 bytes including channel prefix.
3. Known private ACK delivery and retry; test a known direct route with a flood ACK/return-path retry if suitable peer/setup available. Do not equate ordinary ACK success with that specialized test.
4. From an authorized CLI peer, query `get name`, `get tx`, reflected `AB|get name` (or actual app-generated prefix). Verify reply text and prefix; verify remote `reboot` remains restricted. Check unauthorised remote command does not execute. Exercise a 163-byte CLI_DATA reply only if a suitable peer/test fixture is available. Do not require artificial malformed RF injection to accept ordinary functionality; record special security cases not run rather than claim them passed.
5. Confirm no new `PowerDiag`, BLE power settings and ordinary messaging unaffected. Report failures/logs; do not publish before acceptance. User publishes after acceptance and assistant updates next handover from verified HEAD.

Stage 10.2 source ZIP is not a release. No commit/push/merge by assistant. No native test results yet; no Stage 10.3 driver change included.
