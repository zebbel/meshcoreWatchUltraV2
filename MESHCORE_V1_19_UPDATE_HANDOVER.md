# MeshCoreWatch Ultra V2 — Stage 10: MeshCore v1.19.0 update

**Handover date:** 2026-12-06  
**Status (2026-12-07):** Stage 10.1 accepted (11/11), Stage 10.2 accepted (16/16 user-reported) and centralized 510-contact capacity published. Stage 10.3 accepted (13/13), CMake source registration corrected and user-published at `38c12def888aabb45c00b5ea5859868cccbd5c53`. Stage 10.4 native build and six ordinary regression checks passed; nine GPS-specific checks not run. Official Android local CLI confirmed working after Stage 10.4a; cleanup target acceptance 7/7, including GPS status/fix reply and no CliDiag. Stages 10.4/10.4a user-published at `05d6191cb4f887eb42a19cd74908b5ea3b370fe3`. Eight original GPS checks remain untested; physical fixes are not proven by a CLI reply. Stage 10.5 native build and saved BLE name after hardware power cycle confirmed; CLI software reboot produced PMU I2C startup boot loop. Stage 10.5a target acceptance 14/14 including five USB and five battery CLI reboots, custom BLE name and fractional timezone persistence, existing bond and power regressions. Stages 10.5/10.5a user-published at `cdc94b7ea36cf912fd233575826effe8de75702e`. Stage 10.6 compatibility evaluated: existing generic command 50 and 0x8C response path covers upstream repeater subscriptions; host verification passed (39,535 assertions), no production firmware changes, physical interoperability pending.  
**Repository:** [zebbel/meshcoreWatchUltraV2](https://github.com/zebbel/meshcoreWatchUltraV2), branch `main`  
**Release/publication:** Not authorized.

## 1. Baseline and objective

Update the native MeshCore dependency and integrate applicable reliability/security fixes without regressing the existing watch firmware.

| Item | Recorded revision |
|---|---|
| Pre-update watch production commit | `b4007151` (historical previous assessment) |
| Stage 10.2 starting GitHub baseline | `4efa380cb269722871535164c6a6d22a2d25b6b5` (verified HEAD after user publication of 10.1) |
| Stage 10.3 starting GitHub baseline | `c1b4bbc4e9ededacfc38d04cb7f86c514e067a98` (verified HEAD after 10.2 and contact-capacity publication) |
| Stage 10.4 starting GitHub baseline | `38c12def888aabb45c00b5ea5859868cccbd5c53` (verified HEAD after 10.3 publication) |
| Stage 10.5 starting GitHub baseline | `05d6191cb4f887eb42a19cd74908b5ea3b370fe3` (verified HEAD after 10.4 and 10.4a publication) |
| Stage 10.6 starting GitHub baseline | `cdc94b7ea36cf912fd233575826effe8de75702e` (verified after user publication of 10.5/10.5a) |
| Previous MeshCore pin | `75b04ef06def54b348400cb1b138afb6749ffd4f` |
| Current MeshCore gitlink | `a2921870ce519bc05db29e1a8aa6d717ba19624c` (verified at Stage 10.5 baseline) |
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

The user authorized Stages 10.1–10.6, 10.4a, 10.5a and the 510-contact side increment in this development chat, with complete changed/new files delivered in ZIP for local build and watch testing. The user publishes each accepted stage; subsequent stages remain proposals until agreed. Stage 10.7 is required to close the selected scope.

| Stage | Objective | Priority | Status |
|---|---|---|---|
| 10.1 | Update submodule and align native peer-search mapping | High | 11/11 target checks passed; user-published `4efa380c` |
| 10.2 | Validate text security, ACK routing and CLI reply buffers | High | 16/16 target checks reported passed; user-published `c1b4bbc4` |
| 10.2a | Centralized 510-contact capacity | Approved | User-published `c1b4bbc4`; full 510-contact dataset not separately verified |
| 10.3 | Native SX1262 CRC-presence verification | High | 13/13 target checks passed after CMake correction; user-published `38c12def`; special negative RF cases not run |
| 10.4 | New local GPS CLI, native validity and upstream guard evaluation | Medium | Basic target regression 6/15; GPS status/fix reply subsequently confirmed; user-published `05d6191c`; eight original GPS checks not run |
| 10.4a | Android local CLI framing compatibility and diagnostic cleanup | Approved | Cleanup target acceptance 7/7; user-published `05d6191c` |
| 10.5 | Fractional timezone and custom BLE name | Medium | Accepted with 10.5a user testing; published `cdc94b7e`; remaining detailed checks tracked below |
| 10.5a | Bounded PMU startup recovery after software reboot | High | 14/14 target acceptance; published `cdc94b7e` |
| 10.6 | Evaluate telemetry subscriptions | Optional | Existing firmware path verified by host tests; physical client/repeater interoperability pending |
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
- Implement the equivalent native protection using verified SX1262 behavior, not RadioLib code. Test valid CRC, invalid CRC and absent CRC; verify rejected frames never reach the protocol engine and normal RX/TX continues. Implemented as native register `0x076B` bit 4 verification with validated SPI status and post-standby IRQ recheck; see section 10 for implementation, simulation and target gates.

### 10.4 — Local GPS CLI and native validity

- Implement `gps`, `gps fix`, `gps once`, `gps once -s`, `gps period [duration]` and `gps sync` through existing authenticated local companion CLI and native GPSService/TimeService mailboxes. Retain `gps on/off`, `get gps`, `get gps.interval`, `set gps.interval` and smartphone custom variables unchanged. Do not expose coordinates, status, or new acquisition/time operations through remote RF CLI.
- `gps period` accepts bounded unsigned decimal seconds or `s/m/h/d` suffix; maximum 86,400 seconds, zero continuous. Like upstream, setting a period also enables saved acquisition; legacy interval setter remains independent. Preserve position source/sharing and existing persistence.
- Native fix/calendar/quality/freshness protections already cover many baseline validity concerns. Recheck fix type and coordinate bounds at GPSService snapshot acceptance, and configured/running state and strict freshness at TimeService UTC acceptance. Upstream optional stationary fence, satellite/HDOP/stability/jump constraints, time build window, trusted-position dependency, step/drift limits and manual alert acceptance are evaluated but not enabled without a separate mobile-appropriate policy. Preserve time-only GNSS, RTC recovery and phone UTC. No new task, timer, schema, driver, RF or automatic telemetry. Full `GPS_GUARD` equivalence is not claimed. See section 11.

### 10.5 — Fractional timezone and custom BLE name

- Exact signed quarter-hour units, UTC−12 through UTC+14 inclusive. Read the six-byte v1 preferences record (signed whole hours) without writing; convert hours to quarters in RAM. On explicit successful preference save, store a versioned 36-byte v2 record on the same key. Retain the PIN, reject malformed records, and keep identity, bond and SD schemas unchanged. Older firmware cannot read v2 after a save: do not downgrade blindly or erase NVS.
- Local `get tz.offset` / `set tz.offset <decimal-hours>` (e.g. `5.5`, `5.75`, `-3.5`); keep previously allowed remote read-only query and reject remote mutation. No RTC/system UTC, GPS-time, DST or user-owned EEZ display-clock changes.
- Local `get ble.name`, `set ble.name <name>` and `set ble.name` (reset to the existing `MeshCore Watch-<last-three-public-key-bytes>`). Names are validated UTF-8, max 29 bytes in legacy scan response, with upstream-reserved punctuation/control characters rejected. Empty means default. Readback reports saved effective name; changes apply after reboot. Same BLE address/UUIDs/bonds/security/connection timing, no live advertising restart, no automatic reboot. No remote BLE-name command. No buzzer/vibration change. See section 14.

### 10.6 — Optional telemetry subscriptions

- User authorized evaluation/implementation. Pinned upstream repeater subscriptions use existing binary request 50 and 0x8C responses/pushes. Native companion already supports those generic operations; do not duplicate subscription management in watch firmware. Add reproducible host regression checks and integration instructions. Phone/client owns subscribe, renew, unsubscribe and tag correlation; repeater owns expiry and sensor deltas. Real client and RF compatibility remains unverified. See section 16.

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
- [ ] Fractional timezone legacy read/migration, signed fractional readback after reboot; custom/default BLE name advertising and reconnect with existing bond.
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


### Stage 10.2/10.2a target acceptance and publication

On 7 December 2026 the user reported PASSED for all 16 Stage 10.2 checks: native build, boot, BLE/contact list, private and channel send/receive, German characters, emoji, multiline text, private ACK, BLE reconnect, display sleep/wake, battery/USB, remote CLI, reflected prefix, signed messages and flood-path ACK retry (the latter four were marked conditional in the supplied checklist). These are user-reported functional results; no separate detailed RF trace, maximum-length reply, or malformed-frame injection evidence was provided. The user then confirmed GitHub updated. Verified `main` HEAD `c1b4bbc4e9ededacfc38d04cb7f86c514e067a98` (`Text security, ACK and CLI`) and unchanged MeshCore gitlink `a2921870ce519bc05db29e1a8aa6d717ba19624c`. This supersedes historical pending status above.

Side increment 10.2a: user requested 510 contacts within v14 rather than a 1000-contact workaround. Verified current `MeshCoreStorageConfig.h` defines `max_contacts = 510` and statically requires an even value from 2 through 510; `MeshCorePort/CMakeLists.txt` derives the upstream compile definition from that value. No protocol capacity workaround; v14 encodes 510 as 255. Ordinary contact-list operation was reported passed in Stage 10.2; full 510-contact database and measured memory use remain unverified. Keep these changes in all subsequent stages.

## 10. Stage 10.3 implementation record — 2026-12-07

Baseline: `c1b4bbc4e9ededacfc38d04cb7f86c514e067a98`. MeshCore dependency remains `a2921870ce519bc05db29e1a8aa6d717ba19624c` (v1.19.0), protocol v14. The uploaded source archive and existing overlays were used as working copies; the Git blob hashes of all four files changed in this increment, plus the driver public header, `RadioAdapter.cpp` and port CMake file, match the verified GitHub baseline after normalization of line endings where needed. Current capacity 510 and its CMake linkage separately verified in the published source. User explicitly authorized this stage; publication remains the user's action after acceptance.

### Changed files and implementation

- `hardware/SX1262/SX1262.cpp`: native CRC presence gate on completed explicit-header LoRa receive. Verified upstream [PR #3739](https://github.com/meshcore-dev/MeshCore/pull/3739) rejects payloads where the header specifies no CRC. The register address `0x076B` and bit 4 are corroborated by [RadioHead SX126x definitions](https://github.com/mcauser/RadioHead/blob/master/RH_SX126x.h) and the [RadioLib SX126x accessor](https://github.com/jgromes/RadioLib/blob/master/src/modules/SX126x/SX126x.cpp). Semtech SX1261/2 data sheet §13.2.2, table 13-25 specifies the `ReadRegister` SPI transaction. No RadioLib dependency or copied radio implementation.
- Before reading the RX buffer, recheck IRQ flags after the existing standby transition for a previously clean RX candidate. Reject new terminal errors, missing RX_DONE or inconsistent IRQ results. Read the received CRC flag with existing native transfer/lock/BUSY handling, verify standby and command status, then reject absent CRC with `ESP_ERR_INVALID_CRC`. SPI failure and invalid reply fail closed. Existing CRC-error/header-error/timeout rejection remains. Only verified successful reads can set `available=true`, after successful RX restoration. `RadioAdapter` already increments its error count, records `last_error` and returns zero bytes on an error, so no adapter change was needed. No new counter, log spam, public API, packet schema, task, timer, IRQ mask or polling mode.
- `docs/hardware/SX1262.md`, `docs/ROADMAP.md`, and this handover document updated. Only the four complete changed files are delivered; no source deletions, dependency update, SDK configuration edit, data migration, EEZ/application change or application version increment. All other firmware paths are unchanged. Existing continuous RX/standby/buffer design is retained. The candidate path now performs two additional SPI reads (frozen IRQ and CRC register); actual power/time and behavior with closely spaced packets have not been measured. Valid CRC indicates physical-layer integrity checking, not sender authentication; existing MeshCore validation is still required.

### Actual host verification

C++17 built the complete edited `SX1262.cpp` and unchanged native `RadioAdapter.cpp` using the actual public headers and mocked ESP-IDF, GPIO, SPI, board and peripheral functions. The local adapter used the earlier uploaded upstream `Dispatcher.h` (the target header comparison showed only an additive diagnostic flag); no claim of full v1.19.0 target compilation. GCC with `-Wall -Wextra -Werror -Wno-unused-parameter -fsanitize=address,undefined` passed **2,354 assertions**, including all 256 possible CRC-register bytes; correct address, transfer layout, status byte and bit; present/absent CRC; CRC-error IRQ, header error and timeout; unexpected/missing RX_DONE after standby; terminal error latched during standby transition; SPI and invalid-status replies; buffer not read on rejection; unchanged output and no accepted RX accounting on rejection; IRQ drained and RX resumed; maximum 255-byte packet; signal preservation; valid receive after rejection; existing final CAD, TX completion and RX after TX; and no delivery when RX restoration fails. Idle receive performs no SPI. These are modeled-device checks, not physical RF or timing tests. The temporary host harness is not shipped or installed in firmware. ESP-IDF is not available in the assistant environment.

### Install and target acceptance

Extract the Stage 10.3 ZIP over the existing local checkout at `c1b4bbc4e9ededacfc38d04cb7f86c514e067a98`. No files need deleting. Do not update submodules, erase flash/NVS or format SD. Use the usual `idf.py build`, then `idf.py flash monitor`.

1. Native build/startup, smartphone BLE/contact list, reception of ordinary MeshCore advertisements and private/channel messages, outgoing messages and ACKs, normal repeated RX/TX. Verify valid packets still work after an extended display-off interval on battery and after reconnect. Confirm display wake and normal battery/USB behavior. Report actual results and any errors/logs.
2. If a separate controlled radio test fixture is available, exercise a normal explicit-header CRC-enabled test packet, a comparable no-CRC test packet, and a deliberately corrupted CRC-enabled test packet. Use only owned test radios within authorized RF settings; do not modify the watch's production TX CRC. Confirm the valid packet is received, the two invalid cases are not delivered to MeshCore/raw log, and normal valid reception resumes after each rejection. Existing `RadioStatus.receive_errors`/`last_error` may be inspected through the existing status API or available companion statistics; do not add a permanent diagnostic task. An absent-CRC packet that never reaches the receiver is not sufficient proof of the new gate; use a fixture that confirms the receive/error outcome. If no suitable fixture is available, record the two negative RF tests as not run/deferred rather than claim physical verification.
3. No new release or publication by assistant. After ordinary native acceptance and explicit recording of any deferred specialized RF checks, the user decides whether to publish. Next stage 10.4 GPS CLI requires agreed scope; do not start it automatically.

Stage 10.3 implementation and host checks complete; native build, hardware acceptance, specialized CRC RF checks and user publication pending.


### Stage 10.3 target acceptance and publication

The first native Stage 10.3 build and a fullclean rebuild failed at link with unresolved public `hardware::sx1262` symbols and no `libSX1262.a`. The user's local `hardware/SX1262/CMakeLists.txt` had an empty `SRCS` entry. Correcting it to `SRCS "SX1262.cpp"` restored driver component compilation. The previous ZIP did not contain a CMake file; the reason for the missing local entry was not established. The assistant missed the registration check and initially suggested a needless full rebuild. This is now a required delivery check: verify registered sources, include paths, dependencies, public interface and tested-versus-delivered files, not only host compilation. The user corrected the file and reported all 13 target acceptance checks PASSED on 7 December 2026: native build, normal startup, repeater advertisements, private TX/RX, channel TX/RX, ACKs, BLE/contact list, BLE reconnect, RX while display asleep, display wake/sleep and normal battery/USB. The user published `38c12def888aabb45c00b5ea5859868cccbd5c53` (`Native LoRa CRC protection`). Verified that exact published `hardware/SX1262/CMakeLists.txt` registers `SX1262.cpp` and that the MeshCore gitlink remains `a2921870ce519bc05db29e1a8aa6d717ba19624c`. Specialized deliberately corrupted/no-CRC radio fixtures and electrical overhead remain unverified. Stage 10.3 ordinary functional acceptance/publication are complete.

## 11. Stage 10.4 implementation record — 2026-12-07

Baseline: verified `main` HEAD `38c12def888aabb45c00b5ea5859868cccbd5c53`. Upstream `companion-v1.19.0` remains pinned at `a2921870ce519bc05db29e1a8aa6d717ba19624c`; v14, 510 contacts, radio and accepted power/display configuration preserved. The user explicitly authorized 10.4. The uploaded source archive plus preceding source overlays were reconstructed locally; every edited existing file and relevant component registration/integration file matches the published Git blob after LF normalization where needed. The working copy uses the exact user-published 510-contact header, including its comment/whitespace; this file is not changed/delivered by 10.4. No GitHub writes by assistant.

### Upstream comparison and decisions

Reviewed exact target [CommonGpsPrefs.cpp](https://github.com/meshcore-dev/MeshCore/blob/a2921870ce519bc05db29e1a8aa6d717ba19624c/src/helpers/CommonGpsPrefs.cpp), [GpsGuard.h](https://github.com/meshcore-dev/MeshCore/blob/a2921870ce519bc05db29e1a8aa6d717ba19624c/src/helpers/sensors/GpsGuard.h), and companion custom-variable handlers in `examples/companion_radio/MyMesh.cpp`. Upstream `gps period` enables GPS and supports s/m/h/d suffixes; `gps once -s` requests both position and time. Native period maximum remains 24 h; use strict bounded parsing to avoid sign, overflow or suffix-only acceptance. `gps once` uses a transient request and does not change saved enable. Time synchronization is already independently owned and remains so. `gps` reports configured versus applied state; `gps fix` returns local live/eligible cached position but never stale coordinates. New replies explicitly distinguish admission from completion; preserve reflected CLI prefix. No remote GPS command becomes authorized. Existing smartphone `gps`, `gps_interval` and native `gps_source` custom variables, compatibility alias and IDs 40/41 remain unchanged.

Upstream optional `GPS_GUARD` adds stationary reference fence, satellite/HDOP/consistency/jump policy, build-relative epoch window, recent trusted-position requirement, step/drift budget and alert/manual acceptance. Existing native UBX parser already rejects invalid coordinate ranges/fix flags/checksum/frame/calendar fields; TimeService already validates resolved date/time, confirmation when available, range, accuracy, normalized fraction, current/monotonic samples and avoids reusing accepted samples. Native service-boundary checks are strengthened below. The full optional anti-spoofing guard is deliberately not ported or enabled: a fixed-reference fence or new position dependency/time step restriction may break mobile operation or RTC recovery. Time-only fixes remain accepted. Build-date window, drift-step limits, mobile consistency/spoof policy and guard CLI need separate agreed requirements. Configurable first-fix timeout, extra diagnostic commands and movement-triggered telemetry are not part of this increment. This is not a claim of full GPS spoofing protection or complete upstream GPS command parity.

### Changed source and documentation

- New `meshcore/MeshCoreStorage/include/GpsCliStatus.h`: bounded boot-local value snapshot, not wire or stored data. `meshcore/MeshCoreCompanion/include/CompanionPlatform.h` adds three optional callbacks for status, position request and time-sync request. The existing owner host (`meshcore/meshcore/MeshCoreCompanionHost.cpp`) binds them only in local CLI; the remote context retains default null callbacks and its existing restriction branch.
- `meshcore/MeshCoreStorage/include/SettingsPolicy.h`: bounded duration alias parser; decimal-only `parse_gps_interval()` unchanged. `meshcore/MeshCoreStorage/include/NativeCli.h`: new GPS grammar/formatting, local-only after the existing remote gate; period setting commits both values through one existing settings apply. `gps once -s` checks both callbacks exist before submission; if the independently admitted position request succeeds but time is rejected, report partial admission explicitly. No command modifies `share_position` or `gps_source`.
- `services/services/CompanionPlatformBridge.cpp`: copies existing GPSService status, maps phase/fix, suppresses stale coordinates, wires `GPSService::request_position()` and `TimeService::request_sync()`; no new I/O or owning task. Both request paths retain existing suspension checks. `services/GPSService/GPSService.cpp`: validate fix type and coordinate bounds at the existing snapshot trust boundary, before cache or acquisition completion. `services/TimeService/TimeService.cpp`: additionally require running/configured receiver and age strictly below 3 s; preserve independent time-only synchronization, RTC and smartphone UTC ticket bridge. No new persistence, preference, timer, RF, power, SDK, dependency, driver, application/UI or version changes.
- Documentation updated: `docs/services/GPSService.md`, `docs/services/TimeService.md`, `docs/meshcore/Companion.md`, `docs/ROADMAP.md`, this handover. All CMake files remain unchanged, including the corrected SX1262 registration. New header is in the existing public include path; no new translation unit or dependency. No local deletions, migrations or submodule changes.

### Actual host verification and delivery checks

GCC C++17 `-Wall -Wextra -Werror -fsanitize=address,undefined` compiled and linked the complete edited `GPSService.cpp`, `TimeService.cpp` and `CompanionPlatformBridge.cpp`, actual existing `UbxProtocol.cpp`, actual CLI/status/settings/companion headers, and the exact `owner_cli()` function extracted from the edited owner source. The rest of the owner, ESP-IDF locks/logging, RTC, GNSS driver and hardware callbacks were simulated; system time calls were wrapped, so no host clock modification. Passed **42,632 assertions**: 40,118 parser/grammar checks (including 20,000 randomized bounded byte strings with an independent reference and two assertions per input); 2,295 privacy, callback and bounded formatting checks (including reflected-prefix small buffers and partial failure); 190 service/bridge integration checks (one-shot release and timeout, configured disabled/periodic/continuous, cache age and sharing policy, independent position/UTC ownership, valid time-only sync, invalid/future/stale/unconfigured observations, existing phone ticket, suspend and resume); 29 UBX regression checks (calendar validity/leap year, time-only, coordinate validity flags, frame length). No sanitizer errors. Temporary harness is not delivered as source or alternate firmware mode.

CMake script executed the actual `idf_component_register` calls for nine relevant components against a registration-check stub. All declared sources exist, required include directories/dependencies are present, including `SX1262.cpp`, `MIA_M10Q.cpp`, `UbxProtocol.cpp`, existing companion/owner/engine sources and both native services. No actual ESP-IDF configure/link or hardware execution is claimed. Verify final ZIP members are exactly complete changed/new files, and rerun the same harness and registration checks against the extracted delivery. Physical acquisition, time synchronization, smartphone interaction, real shutdown/power and radio regression remain user tests. No special new battery-runtime requirement.

### Install and target acceptance

Extract the Stage 10.4 source ZIP into the existing checkout at `38c12def888aabb45c00b5ea5859868cccbd5c53`. No file deletions, submodule update, `fullclean`, flash erase, NVS reset or SD formatting required. Verify `hardware/SX1262/CMakeLists.txt` still registers `SRCS "SX1262.cpp"`. Run `idf.py build`, then `idf.py flash monitor`. Stop and report any compiler/linker error; no publish before acceptance.

1. Verify native build/boot, BLE connection/contact list, private/channel TX/RX/ACK, receiver advertisements, display sleep/wake, battery/USB behavior and existing shutdown safety. Confirm existing smartphone GPS variables/settings still behave as before.
2. In the authenticated local companion CLI (not a remote node's RF CLI), record current `get gps` and `gps period`. Test `gps off`, `gps`, `gps fix`, and `gps once`: expected queued reply, acquisition on Main, configured enable remains off. Outdoors with usable sky, check `gps fix` for a live or eligible cached position, then verify receiver releases the GPSService request on fix (or times out after 120 s). TimeService may keep its own receiver request. Record unavailable/physical fix not run rather than calling an indoor no-fix result a failure of CLI grammar.
3. Test `gps period 5m` (saved on, interval 300), query `gps period`/`get gps.interval`, confirm `gps period 0` selects continuous and `gps off` restores configured off. `gps period 2d`, `gps period -1` and `gps period 1.5h` must reject without changing settings. Restore original acquisition settings and sharing preferences afterward, so continuous GPS is not left on unintentionally. Persistence/reboot test only if safe to perform; ordinary dirty-save lifecycle unchanged.
4. Test `gps sync` and optionally `gps once -s`, with saved position acquisition off. Replies acknowledge queued work, not the completed clock correction. If usable GNSS time available, check TimeService source/UTC and RTC behavior; ensure no permanent GPS enable or sharing change. Test `AB|gps fix` or the app's actual reflected prefix. From an authorized remote RF CLI peer if available, `gps fix`, `gps once` and `gps sync` must remain restricted; no location exposed. A normal local fix read does not broadcast position. Record any unavailable test as not run.
5. Report acceptance and evidence; user publishes only when satisfied. Stage 10.5/10.6 remain not implemented. Full optional guard parity, specialized negative CRC RF testing, full 510-contact database and electrical measurement remain separate/deferred.

Stage 10.4 source/host checks complete; user native build and basic regression passed. See sections 12–13 for historical Android CLI diagnosis, resolution and outstanding GPS acceptance.


## 12. Stage 10.4a — Local BLE CLI compatibility and diagnosis (2026-12-07)

GitHub HEAD remains `38c12def888aabb45c00b5ea5859868cccbd5c53`; Stage 10.4 is installed locally, not published. User reports six passed basic checks (build, startup, BLE/contact list, private/channel messaging, display sleep/wake, battery/USB), nine GPS checks not run. Official MeshCore Android local Command Line screen for `zebbel_watch` returns `Not Supported` for `gps`, `ver`, `board`, `get name`, and other commands. This is a blocker, not an accepted GPS feature. Root cause is not yet established. User authorized the 10.4a compatibility and diagnostic overlay.

- Verified the two affected original source blobs against the published baseline: `CompanionProtocol.cpp` LF-normalized blob `0e5a7be8854e21cfa216c53c93a8ff799c2d0014`, `CompanionIdentity.cpp` blob `88f4263521af52aea789abeb77b2d161e401fa2d`. `ProtocolInfo.h` unchanged, blob `bd3707787ed3840d980b9a77dd0a287b172a9ca5`. Exact Stage 10.4 ZIP applied locally before edits. The upstream pinned `MyMesh.cpp` confirms command 66, response 29, and the same 82-byte device info with protocol version 14. Do not spoof the upstream firmware version or change IDs.
- `meshcore/MeshCoreCompanion/CompanionIdentity.cpp`: local command 66 removes one optional trailing NUL before the existing strict text validator and bounded zero-filled copy. Embedded NUL, repeated terminators, control bytes and invalid lengths remain rejected; existing minimum two text bytes and frame maximum 258 remain. Remote CLI validator unchanged. Missing callback and invalid text produce diagnostic messages with no contents. The normal response layout remains 29 plus text without wire NUL. No additional authorization or command access.
- `meshcore/MeshCoreCompanion/CompanionProtocol.cpp`: temporary `CliDiag` INFO metadata after each received frame dispatch: input ID and length, immediate response ID and length, error byte only for error response, and DEVICE_QUERY app/firmware protocol versions. No payload, PIN, key, coordinates or command strings. `response=-1` indicates no immediate output (some commands are asynchronous); this is dispatch evidence, not BLE delivery confirmation. Diagnostics are per received frame, not idle polling, and must be removed after resolving the blocker before final acceptance. The diagnostic build may log more during synchronization.
- Host verification: GCC C++17 with `-Wall -Wextra -Werror -fsanitize=address,undefined` compiled the complete actual edited identity translation unit against a modeled companion host, exact dispatch/code/error/result and receive diagnostic block extracted from edited protocol source, exact Stage 10.4 `owner_cli()` extracted from owner source, real CLI/ProtocolInfo/CompanionPlatform/SigningSession/Frame headers and mocked service callbacks. 50,211 assertions passed including 10,000 randomized CLI frames checked against independent length/control validation, plain/NUL forms of existing and GPS commands, reflected prefixes, queued position/sync and settings callbacks, max-length frames, malformed NUL/control rejection, missing callback/identity/storage, unknown command ID, device info and remote restriction. This is not a full native protocol service, BLE stack, Android client or target link test. Nine actual component registration checks passed using a CMake stub, including existing corrected SX1262 and companion source registrations. No CMake, SDK, storage, GPSService, radio, BLE configuration, version or dependency edits.

Extract the 10.4a delta on top of the installed Stage 10.4 ZIP, build and run `idf.py flash monitor`. Disconnect/reconnect the Android app while monitor is running, then send `ver`, `board`, `get name`, `gps`. Copy only `CliDiag` lines and corresponding app replies; no need to share sensitive payloads or unrelated logs. Expect DEVICE_QUERY app version and firmware=14; CLI receive ID=66 and response=29 for valid requests. Response=1 error=1 indicates unsupported, error=6 invalid argument, error=4 bad state. If no ID 66 is received, investigate client capability or BLE transport; if response 29 is generated but app says unsupported, inspect actual submission and client handling. Physical GPS checks remain pending. Do not publish diagnostic overlay or proceed to 10.5 until CLI resolved and temporary logs removed or explicitly agreed otherwise. No GitHub writes by assistant.


## 13. Stage 10.4a diagnostic cleanup — 2026-12-07

User's serial log confirmed two local CLI command 66 frames, each length 8, generating response 29 with lengths 40 and 56 and no immediate protocol error. DEVICE_QUERY reported app=3, firmware=14. The user confirmed the Android app displays correct replies. The exact original cause is not conclusively isolated. User authorized removing temporary logging.

Removed only the `CliDiag` calls from CompanionIdentity.cpp and restored CompanionProtocol.cpp to its published baseline (verified LF-normalized Git blob `0e5a7be8854e21cfa216c53c93a8ff799c2d0014`). The local optional trailing NUL handling, remote validation, dispatch, response framing, input wiping, and all Stage 10.4 GPS changes are retained. Ordinary production logs are unchanged. No CMake, configuration, dependency or version changes.

Physical GPS checks remain untested. Extract cleanup ZIP over installed 10.4a, run `idf.py build` and `idf.py flash monitor`, reconnect Android and verify `ver`, `board`, `gps`, `gps fix` and absence of CliDiag logs. Native rebuild/retest pending. No publication by assistant.

Cleanup host verification: 50,189 assertions passed with ASan/UBSan using the previous CLI handler/dispatch harness updated to assert zero diagnostic log calls for each frame; nine component source/dependency registration checks passed. This is not a full native build.

## 14. Stage 10.5 implementation record — 2026-12-07

### Prior acceptance and verified baseline

The user reported all seven Stage 10.4a cleanup checks passed: native build, startup, Android `ver`, `board`, `gps`, `gps fix`, and no `CliDiag` messages. The user then published the GPS/CLI changes. GitHub latest commit and tree verified at `05d6191cb4f887eb42a19cd74908b5ea3b370fe3` (`GPS improvements`), with MeshCore gitlink `a2921870ce519bc05db29e1a8aa6d717ba19624c`. The original uploaded archive plus the accepted overlays reconstructed all files needed for this increment. Git blob hashes of all edited baseline files matched the published tree (CRLF-to-LF normalization where necessary); separately checked `DevicePreferences.cpp`, the corrected SX1262 registration, affected component CMake files, Bluetooth hardware/bond/timing source, Stage 10.4a CLI identity handler and sdkconfig files. No GitHub writes by assistant. No source deletion, new dependencies or application version increment.

Of the nine original GPS checks not run, the combined `gps` status/`gps fix` CLI reply check subsequently passed. Still not run: existing smartphone GPS settings, one-shot with configured GPS disabled, physical fix/release, `gps period 5m`/readback, `gps period 0`/off, invalid intervals, GPS sync, combined `gps once -s`. Physical CRC-negative RF tests, a full 510-contact dataset and full optional GPS anti-spoofing remain separately unverified/deferred.

### Completed Stage 10.5 changes

- Compared the exact upstream companion `MyMesh.cpp` at the pinned MeshCore revision: `get tz.offset` formats odd quarters with two decimal places and other offsets with one; `set tz.offset` uses decimal hours within −12 to +14; `get/set ble.name` and bare `set ble.name` use saved naming policy and reboot-to-apply. Native implementation intentionally accepts only exact quarter-hour offsets (all current civil UTC-offset increments), rejects malformed/overflow/out-of-range input instead of rounding or using `atof`, preserves existing remote timezone read but no remote mutation. `DevicePreferences.h`, `NativeCli.h`, `MeshCoreEngine.h`, `EngineMessaging.cpp`, and owner host/boot use explicitly named quarter-hour units. No watch UI local clock or timezone/DST policy is modified; UTC, RTC and GPS time remain unchanged.
- NVS `meshcore/deviceprefs`: v1 is 6 bytes (version=1, PIN LE32, signed whole-hour offset); v2 is 36 bytes (version=2, same PIN LE32, signed quarter-hour offset, 30-byte NUL-terminated zero-padded UTF-8 custom BLE name). Existing `DevicePreferences.cpp` reads the returned blob length, so v1 and v2 are both accepted by the new codec. Upgrade conversion is read-only at boot; the next explicit successful PIN/timezone/name save writes v2 using the existing commit path. Missing key remains defaults; malformed/unsupported records fail closed. No new namespace/key or migration of identity/SD/bonds. Existing confirmed factory reset saves default preferences, clearing both offset/name. Old binaries cannot read the v2 record; rollback after a save requires a deliberate compatible conversion of just this record or restoring a suitable saved record, not NVS erase.
- `get ble.name` returns the saved effective name, including the unchanged default `MeshCore Watch-%02X%02X%02X` derived from the last three public-key bytes. Local `set ble.name <name>` saves a validated name, `set ble.name` clears the override. Maximum 29 UTF-8 bytes (existing native legacy scan response limit, not 29 characters); rejects invalid UTF-8, C0/C1/DEL controls, all-space names, upstream reserved characters `[ ] \ : , ? *`, and overlength; no silent truncation. Reuse existing storage-safe/IRQ gates. Apply only at reboot: boot-latched name in `OwnerInternal.h`/`MeshCoreTask.cpp` flows through `MeshCoreCommands.cpp`, `CompanionProtocol.h/.cpp`, `BleTransportAdapter.h/.cpp` to existing Bluetooth configure/registration. Same generated fallback, same consumer, service/characteristic UUIDs, PIN policy, address configuration, bond ledger and connection/advertising timing. No active disconnect/reconfigure, no new task/timer, no new CLI logging. Android name caching or filtering is a physical/client acceptance matter.
- Updated `docs/ROADMAP.md`, `docs/meshcore/Companion.md`, `docs/meshcore/Storage.md`, `docs/hardware/Bluetooth.md` and this handover. No modifications to hardware Bluetooth source, identity, SD formats, GPS, radio, power, SDK, submodules or EEZ application. No files to delete. Native firmware identification and protocol v14 remain unchanged.

### Actual host verification and limits

C++17 with `-Wall -Wextra -Werror -pedantic -fsanitize=address,undefined` compiled and linked the actual preference-storage and BLE adapter translation units with actual headers and CLI parser, modeled NVS/Bluetooth and small SDK/identity/crypto stubs. Also compiled the exact extracted changed owner setters/CLI callback, companion startup, owner activation and boot-latching statements against modeled owner dependencies. Passed 86,532 assertions (48,649 codec and legacy migration; 7,124 parser/formatting/remote permissions; 124 owner and NVS; 42 adapter; 59 boot-path/reboot checks; 30,534 randomized checks over 10,000 seeded iterations). Exhaustive signed legacy offset bytes, all 105 supported quarter-hour offsets and varied PINs/names, malformed records/UTF-8, invalid decimal values, reflected prefixes, NVS failed-write/commit handling, storage/IRQ rejection, cross-preference preservation, unchanged live name, simulated reboot/default restoration and same UUIDs verified. Host NVS failure behavior is a model, not proof of ESP-IDF failure atomicity or real bond survival. The tests do not compile complete NativeEngine, owner, or companion protocol translation units; only the named extracted functions plus actual linked storage and adapter units. No ESP-IDF 6.1.1 toolchain or watch/phone in the assistant environment. Local archived upstream source may be older than target; no full MeshCore dependency build was attempted.

CMake configure/generate with a mocked `idf_component_register` used ten actual component CMake files, checked nonempty source lists, existing paths, selected dependencies, corrected `SX1262.cpp` registration, and `MAX_CONTACTS=510` propagated by MeshCorePort. This is a registration/configuration check, not an ESP-IDF firmware link. All unchanged CMake files retained. No actual target build, NVS upgrade/reboot, advertising scan or physical bond/reconnect verified yet. The same host harness and mock CMake configuration were repeated against a fresh reconstruction of the accepted baseline with the Stage 10.5 ZIP extracted: 86,532 assertions and ten registrations passed again. All 17 repository-relative ZIP entries were verified byte-for-byte, with a successful CRC/integrity check. After this confirmation only the handover wording was updated; the final archive source bytes are identical to the tested delivery. No temporary CliDiag logging, hardware source or CMake changes in the overlay. Temporary host harness remains outside the firmware tree.

### Install and target acceptance

1. Before flashing, optionally record current `get tz.offset`, existing BLE advertising name, node name and contact/channel counts. If rollback is important, retain a suitable secure backup of the existing NVS/preferences (do not share keys/PIN or erase/format).
2. Extract Stage 10.5 ZIP into the existing checkout at `05d6191c`. Normal `idf.py build`, then `idf.py flash monitor`; no fullclean, submodule change, NVS erase or SD formatting necessary. Verify old integer offset readback and original generated BLE name without changing a preference, identity, contacts/channels and existing bond/PIN.
3. Authenticated local Android CLI: `set tz.offset 5.5`, `get tz.offset` (> 5.5), `set tz.offset 5.75`, `get tz.offset` (> 5.75), `set tz.offset -3.5`, `get tz.offset` (> -3.5), invalid `set tz.offset 14.25` and `set tz.offset 5.76` rejected without changes. Restore original offset at end if desired. Verify persisted fractional value after reboot. No expected change to watch clock's separate CET/CEST conversion.
4. `get ble.name`, `set ble.name MeshCore Watch-Test`, `get ble.name` (saved name immediately). Confirm no disconnection on save. Reboot normally (`reboot` if lifecycle preflight allows); confirm actual advertised name (not only saved CLI name), reconnect using existing bond, verify name/offset/PIN/contacts/channels. Android may cache the old name or apply client filters; do not remove bonds or factory-reset just to refresh it. Then `set ble.name`, reboot and verify original generated name and reconnect. If using a different custom name, choose a valid name within 29 UTF-8 bytes.
5. Regression: `ver`, `board`, `gps`, `gps fix`, private/channel TX/RX and ACK, BLE disconnect/reconnect, display sleep/wake and battery/USB. Authorized remote RF CLI can still read `get tz.offset` but cannot set it or access BLE-name commands; test if suitable peer. Report actual Passed/Failed/Not run. Physical GPS checks remain pending from 10.4. User publishes after acceptance; 10.6 remains optional and unimplemented, 10.7 required.


## 15. Stage 10.5a implementation record — 2026-12-07

Baseline remains published `05d6191cb4f887eb42a19cd74908b5ea3b370fe3` with the delivered Stage 10.5 overlay applied locally; Stage 10.5 is not published. The user reported after setting the custom BLE name and rebooting that startup aborted at `AXP2101.cpp:369` (`write(0x42, 0)`, timeout/invalid response), then at line 350 (chip ID mismatch). The log proves the failure precedes MeshCore and BLE initialization. A hardware power cycle restored normal startup and the changed Bluetooth name. The exact electrical cause, including whether reboot interrupted I2C, is unconfirmed. User authorized Stage 10.5a; do not treat remaining Stage 10.5 checks as passed.

### Source changes and safety decisions

- Verified the original PMU driver Git blob (`634e445c3c2d8ea58d2a50081b304b4869580b04`) against published baseline. Verified board, hardware layer, MeshCoreLifecycle and PMU CMake against published blobs (normalizing CRLF where necessary).
- `hardware/AXP2101/AXP2101.cpp` and private `hardware/AXP2101/StartupRecovery.h`: at most three critical initialization attempts, startup-only ESP-IDF I2C bus reset between recoverable failures, 50/100 ms backoff, chip ID gate before any writes on every attempt. ESP-IDF 6.1.1 documents `i2c_master_bus_reset()`. Existing write/RMW helpers unchanged; no normal-operation retry or reset added. All original startup register masks/voltages and W1C policy retained; verify key timing/cutoff and IRQ enables before arming GPIO. Key-policy failure now stops startup after retries instead of only logging. Read back 0x40/0x42 in addition to original 0x41. Optional fuel gauge attempted once per boot; do not replay raw sequential data-port writes.
- Persistent/non-retryable PMU errors or PMU startup GPIO errors stop Main in a suspended state, with initial System no-light-sleep guard retained and Startup barrier unreleased; no automatic reboot from this driver path, no new task. This intentionally sacrifices application startup if critical PMU configuration cannot be established. Hardware cutoff availability depends on actual PMU state. Other board/peripheral failure paths and runtime PMU behavior are unchanged.
- Reviewed existing CLI reboot lifecycle: storage flush, radio stop, response drain and BLE stop before `esp_restart()`. No changes to that path without evidence of a fault there. No new polling, NVS/schema change, settings reset, SDK/config change, application version increment or CMake change. No changes to Stage 10.5 timezone/BLE-name code, bonds, EEZ, GPS or Stage 9.6 power policies.

### Actual verification

C++17 host build of the complete modified AXP2101.cpp with actual private startup helper, existing key/sleep/refresh/power-off helpers and public API; mock I2C register device, GPIO, FreeRTOS, NVS, scheduler and events. `-Wall -Wextra -Werror -pedantic -fsanitize=address,undefined`. Passed 114 independent simulated startup scenarios and 20,649 assertions: fault injection at each of 44 normal critical configuration I2C transactions (timeout before effect and invalid response after possible effect); wrong/missing chip ID; persistent and transient IRQ enable/readback errors; key-policy readback failure; recovery on last attempt; repeated failure, failed bus resets, non-retryable arguments; registration/mutex/GPIO failures; gauge-marker/missing-model failure; USB/battery and invalid initial sample; zero new runtime resets. Verified correct rail masks, key timing, IRQ ownership, no writes without verified chip ID, no retries after exhaustion, no subsequent IRQ setup on critical failure. Main suspend is modeled by an exception in the mock, not physical watchdog behavior. No intentional electrical fault injection on device.

Existing Stage 10.5 host regression suite passed 86,532 assertions (preferences migration, CLI, BLE adapter, boot-latched naming). CMake mock registration/configure checked 13 real component CMake files, including AXP2101/board/hardware plus corrected SX1262 and 510 contacts. These are host and configuration checks, not native ESP-IDF compile/link or physical bus recovery tests. Full target acceptance is pending. No source deletions.

### Install and target acceptance

Extract the Stage 10.5a delta on top of existing Stage 10.5. Run `idf.py build`, then `idf.py flash monitor`; no NVS erase, SD format or preference rollback. Test normal cold startup and several authenticated local CLI `reboot` operations with idle mesh, USB connected and battery only. If recovery occurs, monitor should show `AXP2101: Startup attempt ...` then normal initialization; on exhaustion it should show one `Startup stopped ...` and no repeated abort/reboot from this PMU path. If startup stops, disconnect USB and try hardware power cycle. Send relevant monitor output. Verify saved BLE name and pairing reconnect, original identity/contact/channel dataset, fractional timezone, messaging, display sleep/wake, charger detection, USB shutdown veto and ordinary battery-only graceful shutdown. Do not publish until acceptance; user publishes both Stage 10.5 and 10.5a when satisfied. Stage 10.6 optional; Stage 10.7 remains required. Physical GPS and negative CRC cases remain recorded as untested.


## 16. Stage 10.6 compatibility evaluation and regression implementation — 2026-12-07

### Prior acceptance and verified baseline

The user reported 14/14 Stage 10.5a target tests passed: build/startup, saved custom BLE name, five USB and five battery CLI reboots, existing bond, contacts/channels, fractional timezone persistence, private/channel messaging, display sleep/wake, USB/charger detection, battery-only shutdown and USB shutdown veto. The reported PMU reboot loop did not recur in those ten trials; its electrical root cause remains unconfirmed. The user published the changes and authorized 10.6. Latest commit verified `cdc94b7ea36cf912fd233575826effe8de75702e` (Fractional timezone and BLE name), MeshCore gitlink remains `a2921870ce519bc05db29e1a8aa6d717ba19624c`. LF-normalized Git blobs of 13 local files matched the published tree: this handover, roadmap, Companion.md, AXP2101.cpp/StartupRecovery.h, CompanionAdvanced.cpp/CompanionProtocol.cpp/ProtocolInfo.h, EngineAdvanced.cpp/EngineReceive.cpp/AdvancedFrames.h/AdvancedState.h/PacketData.h. No claim that every original Stage 10.5 detailed CLI test was individually run (legacy offset migration, invalid-input rejection, reset/default BLE name and live rename behavior still require explicit evidence if not previously tested).

### Upstream and native compatibility decision

Reviewed exact pinned upstream [repeater implementation](https://github.com/meshcore-dev/MeshCore/blob/a2921870ce519bc05db29e1a8aa6d717ba19624c/examples/simple_repeater/MyMesh.cpp), [companion implementation](https://github.com/meshcore-dev/MeshCore/blob/a2921870ce519bc05db29e1a8aa6d717ba19624c/examples/companion_radio/MyMesh.cpp), BaseChatMesh receive callbacks, ClientACL.h and LPPDataHelpers.h. The repeater implements request types 0x08 SUBSCRIBE and 0x09 UNSUBSCRIBE with read-only-or-higher ACL, valid scope and LPP-encoded minimum deltas (3–14 bytes); default maximum 3600 seconds, default sensor interval 60 seconds, subject to server build configuration. Push plaintext is caller-selected tag LE32, server timestamp LE32, telemetry LPP bytes. The companion forwards unhandled response plaintext (including padding) as 0x8C, reserved 0, tag/data. A subscription reply reflects the request tag, not the chosen push tag. The pinned room-server implementation did not show an equivalent subscription handler; do not assume room-server support.

The native code already implements the required generic wire operations. Command 50 (0x32) carries full peer public key and opaque request bytes, delegates to `NativeEngine::advanced_command()` / upstream `sendRequest()`, and returns 6 plus flood flag, tag and timeout. Matching binary responses use `encode_advanced_peer()` and unsolicited known-peer responses use `DataPushQueue::push_response()`. `EngineReceive.cpp` gates authenticated upstream callbacks on authorized peers and safe radio state; unsolicited path responses bypass route mutation and reciprocal-path traffic. `CompanionAdvanced.cpp` forwards unchanged 0x8C frames within MTU limits; session changes clear stale queue/result state. Existing 8-frame best-effort data queue prioritizes semantic frames over raw logs. No new firmware source, task, timer, subscription state, schema, power policy, keepalive policy or automatic requests were needed or added. The explicit Stage 10.6 implementation deliverable is the host regression suite and protocol integration documentation, not a second subscription manager. Phone/client owns tag generation, renewal and decoding; repeater owns expiry, authorization and sampling. No standalone watch telemetry UI or smartphone app modifications. Existing login keepalives behave as before.

Known limits: 0x8C does not carry a sender key; the client must use distinct push tags, distinguish solicited tags from subscriptions and handle collisions, late replies and opaque padding. The tag is not cryptographic proof of sender identity to the phone. Native pending-match security intentionally suppresses ambiguous same-tag responses and same-peer responses during login. Pushes are best-effort; no replay when disconnected, queue saturation/MTU/congestion can lose updates. Reconnect does not guarantee old subscriptions have expired: the server may still send with the old tag. No automatic unsubscribe/renew by watch. Normal watch telemetry-sharing and GPS privacy unchanged. Extra traffic arises only from explicit client subscription requests and the repeater's resulting RF traffic; no physical power measurements. Upstream cryptographic and actual scoped RF routing compatibility, client UI availability and repeater behavior require hardware testing. Do not equate protocol compatibility with official Android subscription support.

### Actual host verification and delivery

Added `tests/host/telemetry_subscriptions.py`, `tests/host/telemetry_subscriptions.cpp` and `tests/host/telemetry_stubs/esp_err.h` (outside firmware components). Run on Linux/WSL with Python 3 and GCC C++17: `python3 tests/host/telemetry_subscriptions.py`. The runner extracts exact current production functions for command dispatch, advanced command and response, session transition, pop_advanced, native peer data/path receive and response callback, companion advanced handler and frame output, and compiles actual ProtocolInfo.h, AdvancedFrames.h, AdvancedState.h, PacketData.h against simulated platform dependencies. `-Wall -Wextra -Werror -pedantic -fsanitize=address,undefined`. Passed 39,535 assertions, including subscribe/unsubscribe frame layouts, request/push tag separation, solicited/unmatched direct and path callback routing, denied peer and unsafe tuning, same-tag collision, result duplicate suppression, session clearing, invalid input, owner/radio unavailable, queue/MTU limits, all payload sizes and seeded randomized 10,000 queue iterations. The model starts at already-authenticated plaintext; upstream MAC/encryption, actual RF transmit completion, native link/build, physical BLE and server logic are not simulated as proof. Tests include model-specific failure gates; no new tests of unrelated Stage 9.6 or 10.5 source required because no production files changed. No CMake, SDK, dependency, production source, application version or GitHub changes. No files to delete. Only documentation and host tests in this overlay. No reflash needed to gain the already-present protocol behavior.

### Physical acceptance (not run)

Use a client exposing binary request/response functionality, a repeater with the pinned subscription feature and correctly configured scope/ACL, and an established watch BLE session. See [Companion documentation](docs/meshcore/Companion.md#telemetry-subscriptions-stage-106) for exact request/reply layout and fixture. Verify login, subscribe with positive accepted expiry, observe a sensor-delta push with matching chosen tag and plausible timestamp/LPP value, continue ordinary status requests/messaging, then unsubscribe and check no new updates from that subscription (account for already-in-flight packets); separately test expiry and direct/scoped-flood routes if feasible. Check BLE reconnect without replay of queued old pushes. Client may not expose subscription UI; if no compatible client/repeater available, explicitly defer physical test and proceed to final regression with this limitation recorded. Preserve existing data, bonds and power settings. Remaining physical GPS checks, negative CRC and full contact-capacity checks remain tracked for 10.7. No release authorized.
