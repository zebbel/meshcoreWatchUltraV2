# Controlled lifecycle, reset and shutdown

Authenticated local reboot/import/reset/shutdown uses the single owner. Freeze external admission under snapshot mutex, reject queued commands, active packets/ACK/request and pending RX IRQ; unlock before flushing SD or stopping radio. Preflight failure restores former state and reports real recovery outcomes. Accepted reboot/import waits for response host submission or bounded abandonment, releases companion then reboots; no old-key traffic after identity change. No RF/SD/NVS I/O under snapshot lock. See `MeshCoreLifecycle.cpp`.

## Factory reset

Command 51 exactly `[51,'r','e','s','e','t']`. Preflight flushes, stops radio, confirms exclusive BLE bond classification and original SD. Commit five-byte `meshcore/reset_pending` (version1, card serial LE32) before destructive work. OK means committed intent, not completed reset. Ambiguous marker commit reboots with traffic frozen to resolve durable state. Recovery precedes identity load and RF/BLE startup:

1. Mount/verify original card, release.
2. Verify exclusive scope and remove only classified SDK security peers; confirm no unclassified security records.
3. Recheck original card; remove only `/sdcard/meshCore/settings.bin`, `contacts.bin`, `channels.bin`, reject nonregular paths. Missing files already reset.
4. Commit default device preferences.
5. Generate and commit a new validated random native identity distinct from old readable public key; wipe temporary private buffers.
6. Clear and commit reset marker only after success and cleanup; normal load constructs defaults and ordinary lazy write recreates files.

Failure stops recovery with marker retained and RF/BLE inactive; reboot with original card to retry. Never format SD, erase unrelated keys or remove arbitrary files. Reset is logical destruction of MeshCore data, not forensic secure erase. Normal dirty writes are not transactional.

## Bond ownership

SDK bonds are device-wide. `bleownership/scope` records exclusive service or permanent shared scope; `peers` is versioned 32-peer identity-address ledger (226 B). Enrollment requires matching authenticated/encrypted/bonded/subscribed exclusive service session; owner attempts when safe. Unknown peers, shared scope, capacity/persistence/SDK failures refuse reset. Earlier bonds can be classified only on actual exclusive authentication. Recovery initializes required SDK store before normal service registration, enumerates/removes ledger-listed peer records, checks none remain, tears down controller and commits empty ledger only on success. No blanket bond deletion or automatic ownership migration. Actual NimBLE deletion/fault recovery remains to be demonstrated on hardware.

## Hardware shutdown

Local `poweroff`/`shutdown`: same preflight; require no SD consumer and exactly companion BLE consumer, complete/abandon response then release BLE and confirm resources. AXP2101 reads register 0x10, preserves bits and sets bit 0. Do not read back a potentially unpowered device. If execution continues after 1 s, report failure and restore radio/companion where possible, unfreeze admission. No substitute sleep or reboot reported as power-off. Remote destructive commands forbidden. Actual physical reset/import/PMU shutdown deferred; do not invoke on ordinary data without user approval and backup.
