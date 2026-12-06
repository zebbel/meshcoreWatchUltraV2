# MeshCoreWatch Ultra V2 — Stage 10: MeshCore v1.19.0 update

**Handover date:** 2026-12-06  
**Status:** Source-level assessment complete; implementation not started or authorized by this document.  
**Repository:** [zebbel/meshcoreWatchUltraV2](https://github.com/zebbel/meshcoreWatchUltraV2), branch `main`  
**Release/publication:** Not authorized.

## 1. Baseline and objective

Update the native MeshCore dependency and integrate applicable reliability/security fixes without regressing the existing watch firmware.

| Item | Recorded baseline |
|---|---|
| Watch production commit | `b4007151` (from previous assessment; verify HEAD before work) |
| Current MeshCore pin | `75b04ef06def54b348400cb1b138afb6749ffd4f` |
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

## 3. Proposed Stage 10 roadmap

This is the previous assessment's proposed roadmap, not a user-approved implementation queue. Recommended first scope is 10.1–10.3; agree any expansion before implementation. 10.7 is required to close the selected scope.

| Stage | Objective | Priority | Status |
|---|---|---|---|
| 10.1 | Update submodule and align native peer-search mapping | High | Proposed |
| 10.2 | Validate text security, ACK routing and CLI reply buffers | High | Proposed |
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

This handover consolidates the previous source-level assessment supplied by the user and the Stage 9.6 user-confirmed test results. Release metadata, commit count and source-level findings are carried forward from that assessment, not independently revalidated during handover creation. No Stage 10 code change, build, hardware test or publication has been performed. The exact full watch baseline SHA and current HEAD must be verified before implementation.
