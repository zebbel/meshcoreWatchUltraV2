# Persistent data and storage ownership

[Manual home](../README.md) · [Section index](README.md)

[MeshCore](README.md) · [SD](../hardware/SD.md) · [NVS](../hardware/NVS.md) · [Data types](Types.md)

One native authoritative dataset in PSRAM. Store owns validated codecs, dirty batching and NVS/SD lifecycle. Do not maintain a second authoritative contact/channel store or edit persistent files behind owner. Read snapshots with matching collection revision.

```mermaid
flowchart TD
O["MeshCore owner"]
O --> D["Native dataset RAM"]
D -->|Dirty batch / lifecycle flush| S["Store codecs"]
S -->|Named SD request / Session| F["SD files"]
O --> N["NVS identity and preferences"]
O --> I["Volatile message repositories"]
```

| Data | Location / format |
| --- | --- |
| Identity | `meshcore/identity`, 96 B native private64/public32 (never expose private bytes) |
| Device preferences | `meshcore/deviceprefs`, 36 B v2: version, PIN LE32, signed UTC offset in quarter hours, 30 B NUL-terminated UTF-8 BLE-name override; reads legacy 6 B v1 PIN and signed whole-hour offset |
| Pending reset intent | `meshcore/reset_pending`, 5 B v1 + original SD serial |
| BLE scope and peers | `bleownership/scope`, `bleownership/peers` hardware-owned |
| Settings | `/sdcard/meshCore/settings.bin`, v7 137 B; reads supported versions 1–7 |
| Contacts | `/sdcard/meshCore/contacts.bin`, v1 count + 151 B records |
| Channels | `/sdcard/meshCore/channels.bin`, v1 stable slot flags and occupied records |
| Messages | RAM only |

Explicit little-endian codecs, not raw C++ layouts. Device preferences v1 convert signed hours to signed quarter hours in RAM; no migration write just for boot. Explicit successful PIN, timezone or BLE-name save writes v2 on the same key. Empty BLE-name override selects the existing identity-derived default; malformed records fail closed. PIN is preserved on timezone/name save, and both new fields reset with existing confirmed preference reset. Older firmware cannot read v2 after save; rollback requires a compatible preference-record conversion or secure backup, not flash/NVS erase. The settings v7 record includes GPS enabled/interval, repeater retention/cleanup durations (default 0 and 43200 seconds), GPS timeout and On-demand selection. Save only when dirty; older supported records supply defaults for absent fields. Unsupported versions are rejected. Missing initial files may construct defaults; malformed existing files fail instead of substituting defaults. Generate identity only when genuinely missing; ambiguous read/validation error fails closed. Keep unrelated namespaces and files. SD card serial must match before later writes/reset. Ten-minute dirty batch policy (`write_interval_seconds=600`); no clean-data polling. Ordinary writes are not transactional. A save acknowledgment is not promised on settings queue acceptance; check dirty/error/batch status. Graceful shutdown and USB suspension flush before RF/BLE stop; emergency cutoff may lose changes.

## Temporary USB storage access

The [coordinated owner lifecycle](Architecture.md#usb-storage-suspension) freezes admissions, drains pending work, flushes the dataset and parks MeshCore before an external raw owner can take the card. The RAM dataset remains authoritative during suspension. Once raw ownership is released, owner-only `Store::verify_card(now_us)` uses the ordinary named filesystem consumer to check that the original card mounts and has the expected serial. It does not reload the dataset, write persistent records, or create directories. Cleanup must complete before RF/BLE restart; a retained request from a failed verification is released on explicit retry. The cached storage-space information still describes the last ordinary storage access. USB mode does not support externally modifying MeshCore files or hot-replacing the live dataset.

## Reset and reboot

Authenticated local reboot/import/reset uses owner lifecycle preflight, not arbitrary application calls. Reset commits card-bound intent after safe flush/radio stop and exclusive BLE bond classification. Recovery before normal startup verifies original card, removes only owned files and recorded peer bonds, writes defaults and new validated identity, clears marker only after success. Failure retains marker and RF/BLE inactive. No blanket bond deletion, flash erase or format. Destructive operations require explicit authorization and backups. Current power-off uses Main PowerService, not direct MeshCore PMU write.

See [storage codec](../../meshcore/MeshCoreStorage/StorageRecords.cpp), [reset journal](../../meshcore/MeshCoreStorage/include/ResetJournal.h) and [PowerService](../services/PowerService.md).
