# MeshCore persistence and dataset

One native authoritative dataset in PSRAM. Store owns codecs, checked validation, NVS records, SD request/release and dirty batching. `StorageRecords.cpp` contains serialized records, `StorageCodec.h`/`StorageInternal.h` private codec/policy helpers, `StorageValidation.cpp` shared validation, `StorageReset.cpp` exact owned-file removal; identity/preferences/reset records have their own implementation files. No schema change in production-only cleanup.

## NVS

| Namespace/key | Format |
|---|---|
| `meshcore/identity` | 96 B: private64/public32 native identity |
| `meshcore/deviceprefs` | 6 B: version1, PIN LE32, offset i8 |
| `meshcore/reset_pending` | 5 B: version1, original SD serial LE32; only while reset pending |
| `bleownership/scope`, `bleownership/peers` | Hardware-owned scope and bounded ledger, see lifecycle |

Identity generated with native hardware-seeded RNG only on genuinely missing key; validate public/private relation and commit before use. Corruption/read error is fault, not permission to regenerate. Explicit authenticated import/reset separate. Public identity contains no private bytes. Preferences default automatic PIN and UTC offset zero if missing; reject invalid persisted record. Preserve unrelated NVS.

## SD formats

Files below are under `/sdcard/meshCore/`. Integers little endian, explicit codecs, no raw C++ struct persistence. Read legacy settings versions 1/2 as supported; write current v3 on next dirty batch, not merely because old version loaded.

| File/version | Layout |
|---|---|
| `settings.bin` v1 | 45 B |
| `settings.bin` v2 | 115 B |
| `settings.bin` v3 | 119 B; retention LE32 at offsets 115..118 |
| `contacts.bin` v1 | version u8, count u16, then 151 B records |
| `channels.bin` v1 | version u8, slot count u8, then used flag u8 per slot; occupied record name32, key length u8, key32 |

Contacts max 400, stable channel slots 40. SD key lengths 16 or 32; companion wire channel key 16 only. Settings defaults node `MeshCore Watch`, 869618000 Hz / 62500 Hz / SF8 / CR denominator 8 / 10 dBm, CAD on, repeating/share-position false, retention 86400 s. `SettingsPolicy.h` rejects repeating, RX delay milli >20000, airtime factor milli >99000 and invalid values rather than silently clamp/rewrite. Retention range 1..31536000 seconds. Reject malformed existing data and preserve file. Missing initial files may construct defaults (including Public channel) and schedule ordinary writes; never substitute defaults for existing invalid file.

## Lifecycle and durability

Initial load requests original card, reads/validates and releases successfully before loaded status allows independent radio/BLE startup. No loaded state on release error. Missing card requires explicit reload; no live dataset replacement. RAM changes mark independent dirty bits. First dirty event sets absolute monotonic deadline, default 1800 s, production configuration `MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS`; later dirty changes do not postpone it. Defer while native packets, ACK/advanced request, RF IRQ/operation or other unsafe owner state pending. Request original card, validate serial, write only dirty files, check flush/fsync and cleanup; retain failed dirty data and retry, distinguish release/cleanup fault. Do not write unrelated files. No SD mount polling when clean. Explicit lifecycle can flush before stop if safe.

Writes are direct destination updates, not atomic replacement or general power-loss journal; interrupted write can corrupt data. Reset journal covers reset intent only. No SD transaction redesign or settings migration to NVS without separate decision. Text/binary/CLI history is volatile. See [SD](SD.md), [MeshCoreResetLifecycle](MeshCoreResetLifecycle.md), [MeshCoreTask](MeshCoreTask.md).
