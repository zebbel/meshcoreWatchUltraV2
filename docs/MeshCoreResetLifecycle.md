# Reset and shutdown — 4.6.6e Part 2

Baseline: 4.6.6e Part 1, target ELF `34ee430b8...`, ESP-IDF 6.1.1. All 17 LOCAL and 34 general STORAGE checks passed along with prior suites. Runtime PSRAM 640656 B. Part 2 is implemented, target compilation and isolated target acceptance pending. Advertised companion version stays 7.

## Factory reset

Authenticated local companion command 51 requires exactly `[51,'r','e','s','e','t']`. Remote CLI cannot invoke it. Owner preflight freezes new work, rejects outstanding radio/protocol work, flushes dirty storage, stops radio, confirms the current exclusive BLE bond and all stored peers, and checks the original SD card. A preflight failure resumes the previous radio state and command admission. No destructive operation begins until the reset intent is committed. A five-byte NVS record `meshcore/reset_pending` contains version 1 and the original card serial as LE32. OK acknowledges committed intent, not completed reset. Even on ambiguous marker commit failure, reboot with traffic frozen to resolve the persisted state. The existing bounded response submission/abandonment boundary precedes reboot.

Before normal identity loading, radio or BLE startup, recovery runs these ordered steps:

1. Mount and verify the original SD card, then release it.
2. Check exclusive Bluetooth scope and remove only the classified peers using SDK peer deletion; confirm no unclassified security records remain.
3. Recheck the card and remove only `/sdcard/meshCore/settings.bin`, `/sdcard/meshCore/contacts.bin`, `/sdcard/meshCore/channels.bin`. Reject nonregular paths. Missing files are already reset. Never format, enumerate arbitrary user files, or delete directories.
4. Commit default device preferences (automatic pairing PIN, UTC offset zero).
5. Generate a validated random MeshCore identity, distinct from the currently stored public key when readable. Commit the existing 96-byte identity format, wiping temporary private material. A retry may generate another identity before any is exposed on air.
6. Clear and commit the reset marker only after successful preceding steps and resource cleanup. Normal startup loads defaults including Public channel and empty contacts. Runtime text/binary/CLI state is cleared by reboot; normal lazy storage writes recreate the dataset.

Failure stops recovery and leaves RF/BLE inactive. Reboot with the original card to retry. No automatic formatting, arbitrary NVS namespace erase, or alternate-card recovery. This is a resumable logical reset, not forensic secure erasure of flash/SD. Normal SD writes remain nontransactional; the journal only covers the reset transaction. Reset is destructive to MeshCore identity/settings/contacts/channels; do not invoke it on the user's actual installation during read-only verification.

## Bluetooth bond ownership

NimBLE security records are device-wide. The added `bleownership` NVS namespace records `scope` and a versioned bounded 32-peer identity-address ledger `peers` (226 bytes). Scope records the first registered service; registering a different service makes scope shared permanently. Enrollment requires authenticated, encrypted, bonded and subscribed exclusive service use and matching connection/session generations. The owner attempts enrollment once per ready session when storage/radio is safe, and checks it explicitly on reset. Never log peer addresses or credentials.

Reset fails before marker creation if the scope is shared, any existing bond cannot be classified, ledger is full and a new peer cannot be recorded, or persistence/SDK checks fail. Older bonds are classified only when their peer authenticates to the exclusive service; ownership before introduction of the ledger cannot be proven. No blanket device bond deletion or automatic ownership migration. A shared scope requires a future explicit ownership policy, not manual NVS erasure. If an unknown bond appears after acceptance, recovery fails closed before SD deletion. At recovery, temporarily initialize NimBLE/store before service registration, enumerate local and peer security records, delete ledger-listed peers using the SDK, check no security records remain, deinitialize the controller, and commit empty ledger only on success. No advertising or host task for this operation. This sequence requires real SDK/target verification; host mocks cannot establish durability or actual controller lifecycle. Phone may need to forget old pairing and re-pair after an actual authorized reset.

## Shutdown

Local CLI `poweroff` and `shutdown` share the existing owner lifecycle preflight, require no SD consumer and exactly the companion as BLE consumer, and wait for response submission/abandonment. Stop BLE, check released SD and BLE resources, then request AXP2101 hardware power-off under its PMU mutex. Read common configuration register 0x10, preserve all bits and set bit 0 (XPowersLib AXP2101 shutdown implementation, https://github.com/lewisxhe/XPowersLib). No readback of a potentially unpowered chip. If execution continues after 1 second, report failure and attempt to restore radio and companion, releasing the admission freeze. No light-sleep or reboot fallback for shutdown. Remote CLI remains prohibited. Physical behavior on USB and battery is not verified. No new permanent tasks or periodic polling.

## Verification

Fresh host evidence: actual journal, scoped bond code and Store reset code with test-only filesystem root, mock NVS/SD/NimBLE: 33/33; actual companion parser with simulated delayed transport: 36/36; existing signing/CLI helpers 34/34, preference/lifecycle mocks 17/17, inbox/sync/data/CLI/scope helpers 80/80; BLE queue wiping regression passed. Extracted new RESET_TEST 17/17 with mock identity. GCC C++17 warnings-as-errors and ASan/UBSan for host harnesses. No complete ESP-IDF or upstream SDK checkout available; full owner/hardware integration not compiled here. No claim of live deletion, actual reset recovery, hardware power-off or NVS durability from these tests.

Target fixture adds 17 isolated checks for marker codec, failure stages/retry, exact file allowlist, ledger codec and scope, isolated native key generation/signing, PMU register operation through callbacks, local/remote shutdown permission. General STORAGE count increases to 35. Fixture must not delete any real file/bond, change real identity/preferences, reboot or power off. Normal BLE startup may persist new ownership metadata; this is separate from the isolated fixture. Expected suites: ADVERT 16, MESSAGE 15, INBOX 15, SYNC 20, ADVANCED 17, SCOPE 10, DATA 38, CLI 28, LOCAL 17, RESET 17, STORAGE 35, all zero failures.

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Apply complete overlay on verified Part 1. Main/hardware entry selection included unchanged. Real factory reset, live identity import, live PIN persistence, shutdown and real repeater interoperability remain deferred until separately authorized appropriate tests. No SDK config edits, upstream edits, SD format, GitHub writes or release increments. Next after isolated acceptance: 4.6.6f full protocol audit.

## 4.6.7b owner restructuring

Lifecycle coordination now resides in `meshcore/meshcore/MeshCoreLifecycle.cpp` and uses the same singleton Runtime. Radio and BLE stop/recovery outcomes are recorded and reported, and failed restoration is no longer silently discarded. Persistent journal, SD serial verification and exclusive bond ownership policies unchanged. Actual reset/shutdown/SDK recovery remains unverified.
