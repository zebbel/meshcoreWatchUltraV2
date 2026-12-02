# 4.6.7d Part 3 — Final practical integration gate

> **Current status — 2026-12-02:** 4.6.7d Part 3 accepted within agreed scope: 307/0, user confirmed all three phone messages appeared once; final second-reconnect/settle line not supplied. See [4.6.7e current production baseline](MeshCoreProductionBaseline.md) for authoritative evidence, outstanding coverage and current build instructions. The original implementation-time text below is retained as historical evidence.


Status: source candidate, target acceptance pending. Apply after the accepted 4.6.7c, 4.6.7d Part 1 and Part 2 source ZIPs. No release or GitHub publication authorized. This consolidates the remaining practical integration checks into one target verification run, followed by 4.6.7e ordinary startup and documentation. No production source, persistent format, SDK, upstream pin, capacity or permanent task changes.

## Accepted Part 2 evidence

User target log `Pasted text(6).txt`, ESP-IDF 6.1.1, ELF `1a4ed725b...`: 301 reported passes including aggregate checks, no failures. EventBus 8/8; isolated integration 35/35; live integration 9/9; protocol 20/20 with advertised=14; storage 36/36. Actual owner workload: 512 attempts, 160 accepted and processed, 352 full, zero other errors; eight rounds, 490004 us; queue high-water 16, maximum command batch 4; 48 engine and BLE service passes, 32 backlogged passes. No BLE requests arrived during that workload; normal phone initialization earlier reported 49 commands/158 submitted responses with no failures. 5329 mutex acquisitions, max held wall interval 1663 us, max wait 19311 us. Timing includes scheduling and instrumentation. Runtime 641064 B, engine 633440 B, PSRAM free 7729940 B; internal free after BLE startup 226275 B. Owner/Main/verification remaining stack 12496/1488/17636 B. 108 contacts, two channels, clean SD; no physical RF RX.

## Part 3 implementation

- `main/verification/VerifyStability.cpp`: six checks in the existing temporary verification worker. Six bursts of 64 public read commands for nonexistent `UINT64_MAX` message ID, spaced across 12 seconds, 20-second overall deadline. Exact admission/processing/completion checks, bounded snapshots, owner service progress and fixed runtime allocation checks; logs sampled heap minima and endpoint values, owner stack and observed BLE traffic/generation. The probe does not mutate any actual message or settings. No new RF or BLE traffic is generated. A heap sample is observational, not proof of no leaks. Do not execute public inbox-changing commands during this probe. Existing normal phone activity can legitimately change heap observations. No additional permanent task, no new polling outside the finite fixture. The existing Main verification deadline is 60 seconds; retain that independent gate.
- `main/CMakeLists.txt`: explicit addition to the hardware-verification-only source list. `VerifyProtocol.cpp` requires all six checks after the successful Part 1 and Part 2 gates; no existing pass count is replaced or increased. The previous 301 reported checks remain expected, plus six = 307 automatic reported checks (including aggregate checks).
- `tests/host/final_integration/`: standalone optional Linux/WSL GCC host test. Links the actual repository `MeshCoreStorage.cpp` orchestration and uses the actual lifecycle preparation and reset recovery templates. SD request/session/release/card, record load/save, directory creation, free-space and clock functions are mocked. `mkdir` intercepted by GNU linker's `--wrap` and never accesses `/sdcard`. There is no actual file serialization, card, NimBLE, NVS, PMU or RF access. Never compile this harness as a firmware component. The seven source/header files reconstructed for this run were checked against their GitHub blob hashes; existing MeshCoreData, storage config, lifecycle preparation and RadioConfig headers also match the pinned commit. Host stubs remain in this standalone test directory.
- Reuse the existing `MESHCORE_VERIFY_LIVE_SYNC` interactive fixture for two real phone disconnect/reconnect cycles and three local-only test messages. No extra firmware instrumentation or separate flash is needed. The phone must use the existing official Public channel key and valid device time. Actual app display and no duplicates require the user's confirmation. Existing `BLE_TEST: Link memory` reports free heap at advertising/ready transitions; compare like states, not connected against disconnected. Live-sync opt-in can change allocation layout versus the preceding OFF build; compare samples within this same build. The interactive test is not part of the 307 count.

## Host evidence (actually run)

GCC C++17 `-Wall -Wextra -Werror`, ASan and UBSan: 30/30 Store/lifecycle/reset assertions passed. Actual Store code tested with mount/session/record-load errors, release failures holding ownership, explicit reload, early batch guard, dirty retry, changed-card rejection, partial record-class failure and cleanup-only retry. Actual `lifecycle::prepare` combined with `Store::flush` tests busy rejection, flush failure, IRQ-after-flush, radio-stop failure and successful frozen admission. Actual `recover_reset` template tests each of six interrupted steps and successful retry, with simulated marker and callbacks. Does not execute actual `MeshCoreLifecycle.cpp` recovery, real Store codecs or real SDK fault paths.

Actual new `VerifyStability.cpp` compiled against simulated owner snapshots, admission, completion, timing and service APIs with the same compiler warnings and sanitizers: nominal 6/6; two deliberately negative runs (no engine service, incorrect terminal command result) each failed the intended assertion. Mock main CMake checks passed for ordinary, verification and live-sync configurations. Target SDK, actual native engine/upstream link and real target timing unavailable here. No fresh full baseline target run claimed.

Optional rerun of already executed host test on Linux/WSL from project root:

```sh
bash tests/host/final_integration/run.sh
```

Expected `STORE_FAULT_HOST_TEST: FINISHED passed=30 failed=0`. No device connected or real SD files required.

## Single final target verification round

Extract ZIP at project root over Part 2. Preserve active sdkconfig, submodules, SD data and NVS. Connect the official phone app normally. No factory reset, shutdown, real radio TX or storage-write fixture requested. Existing ordinary firmware persistence may still occur from normal app activity.

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_LIVE_SYNC=ON -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Automatic summaries (if complete and successful):

```
EVENTBUS_TEST: FINISHED passed=8 failed=0 expected=8
INTEGRATION_TEST: FINISHED passed=35 failed=0 expected=35
LIVE_INTEGRATION_TEST: FINISHED passed=9 failed=0 expected=9
STABILITY_TEST: FINISHED passed=6 failed=0 expected=6
PROTOCOL_TEST: FINISHED passed=20 failed=0 (... advertised=14)
STORAGE_TEST: FINISHED passed=36 failed=0
```

Follow the existing `LIVE_SYNC_TEST` prompts after automatic checks finish. (1) Connect the phone and open the configured Public channel; confirm Connected 1 appears, then disconnect. (2) Leave disconnected until both offline injections finish and the log requests reconnection; reconnect and confirm Offline 2 and Offline 3 appear in order. (3) Disconnect again when prompted, reconnect when instructed, and remain connected for final five-second settle. Expected `LIVE_SYNC_TEST: FINISHED: watch-side checks passed; confirm all three named messages appear exactly once in official app...`. The watch test retains unread copies; fixture messages may remain in phone history and watch volatile inbox until normal restart. Each interactive phase is bounded by the existing 120-second deadline. If the existing Public channel/valid time is unavailable, or manual steps cannot be performed, record the interactive gate as deferred; do not claim it passed. A failed automatic test is not accepted. Send the log and confirm phone-visible result.

## Scope and next step

Practical final integration gate, not full fault certification. Actual concurrent production EventBus event loss, sustained simultaneous BLE/RF traffic, prolonged leak testing, actual Store codec/device I/O failure, full owner recovery under failed NimBLE/PMU, true RF/CAD timing and destructive reset/power-loss remain outstanding or deferred. No further isolated test expansion planned before application API work unless the target results reveal an issue. The 4.6.7e ordinary production build must explicitly set all verification flags OFF, verify normal startup and phone connection, confirm fixture symbols absent and record the coverage gaps in the consolidated docs. No GitHub writes or release increment.
