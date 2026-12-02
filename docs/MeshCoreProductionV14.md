# MeshCore 4.6.7c — Permanent protocol v14

> **Current status — 2026-12-02:** 4.6.7c target accepted: 249/0, permanent v14. The ordinary startup gate is pending. See [4.6.7e current production baseline](MeshCoreProductionBaseline.md) for authoritative evidence, outstanding coverage and current build instructions. The original implementation-time text below is retained as historical evidence.


Status: source candidate; target compilation and regression pending. Baseline: `ea5742feebb79376613d3c534b581971aa8928e9` (4.6.7b), with supplied target log reporting 249/249 checks. No GitHub writes or release version increment. This document supersedes older candidate-only build procedures; historical logs and plans remain intact.

## Changes and invariants

- Both ordinary and verification builds advertise protocol 14. DEVICE_QUERY response is 82 bytes, with configured little-endian PIN, repeat flag 0 and current path-hash mode. Native development identification is `native-v2/4.6.7c`, not upstream firmware branding or a published release. The legacy 80-byte helper is retained for isolated regression only.
- The smartphone's independent app-target version is unchanged: text/CLI sync versions below 3 retain legacy layouts, newer versions retain modern layouts; GPS variables retain the existing threshold of 14. The 59 command IDs, storage formats, capacities, native engine and owner layout are unchanged. Existing protocol tests now use the production constant and compare the firmware field. Suite counts remain unchanged.
- `MESHCORE_VERIFY_PROTOCOL_V14` is no longer an option or compile definition. A stale truthy cache value produces an explicit configure diagnostic; remove it with a clean build or reconfigure once with the obsolete flag OFF. No old flag is required for either build.
- Hardware verification, live-sync, write and restart fixtures default OFF. Live sync, writes and restart require hardware verification; live sync cannot be combined with writes or restart. The live-sync property is exported to component CMake; the engine's PUBLIC layout macro is retained. The ordinary entry point and explicit source lists remain unchanged. `MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS` and upstream capacity macros remain unchanged.

## Packaging verification

- The source ZIP contains the eight complete modified build/source files and this milestone document. All eight original source files were independently verified against GitHub blob SHA-1 identifiers from the pinned baseline before applying the 4.6.7c changes. The ZIP does not replace the two historical documents MeshCoreCheckpoint.md and MeshCoreProtocolConformance.md; this milestone document supersedes their older candidate-only instructions. GitHub access is read-only for this delivery; no direct Git clone or ESP-IDF toolchain was available.
- Actual modified `ProtocolInfo.h` compiled in a C++17 host harness with simulated SDK-dependent settings: 872 assertions passed under ASan/UBSan, and 872 again with the obsolete macro manually defined as 0. Checks cover command length bounds, all 59 IDs, exact v14 query fields, PIN, hash modes, repeat disabled, buffer guards, and legacy helper. The harness does not exercise live CompanionProtocol dispatch or BLE.
- CMake with mocked ESP-IDF build-property and component-registration functions: all 16 verification-flag combinations behaved as intended; stale ON rejected and OFF recovery passed. Mock checks include ordinary/fixture source selection and PUBLIC engine layout macro. This is not a real ESP-IDF configure or link.
- The message-sync encoder and its app-version selection are unchanged; existing target SYNC/CLI suites must be rerun. No target build, physical RF or smartphone tests performed for C in the packaging runtime.

## Read-only target verification

Preserve sdkconfig, NVS, SD and pinned dependencies. From the project root, after extracting the C source ZIP into the existing project root (overwrite the changed files; do not delete other files):

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Expected ADVERT 16, MESSAGE 15, INBOX 15, SYNC 20, ADVANCED 17, SCOPE 10, DATA 38, CLI 28, LOCAL 17, RESET 17, PROTOCOL 20, STORAGE 36 (249 reported checks including aggregates, zero failures), `advertised=14`. Confirm existing identity and dataset, authenticated app initialization, native build label and zero transport failures. Do not execute destructive commands.

## Ordinary target build

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Confirm normal app_main, no verification suite execution, v14 capability in the smartphone, existing contacts/channels and identity, BLE reconnect and continuous RX. Retain the same card and SDK configuration. Do not erase NVS. A live-sync verification build is still opt-in and is part of the 4.6.7d matrix; physical RF, true reset/shutdown, SD fault/durability and sleep checks remain deferred. Protocol version promotion is not exhaustive v14 certification or release authorization.
