# SD driver

Shared SPI2, GPIO21 CS, 10 MHz SD clock and eight file handles. Named ownership (16 slots, names max 31 bytes); first request powers/mounts FAT at `/sdcard`. Last successful release unmounts and powers off. Request/release state is explicit, no background worker or idle polling. Query availability and actual errors; never format automatically.

`Session` serializes filesystem use via the recursive SD mutex, PM guard and Board gate in that order; the SDK bus lock comes after Board. Same-task/same-consumer nested sessions are allowed. Acquisition timeout 10 s. No other SPI access, waits on another task or cross-consumer nesting within a session. Use short sessions and release before any radio work. The last-release result matters: failure can leave ownership or hardware in a fault state; follow returned status, retry only when valid, reboot for terminal cleanup failure. No permanent no-light-sleep lock after cleanup.

MeshCore requests as its own consumer for load/dirty batch/authorized lifecycle. Verify original card serial for later writes/reset. Keep unrelated files intact and distinguish ordinary nontransactional writes from card-bound reset intent. See [MeshCoreStorage](MeshCoreStorage.md). Do not use manual mount/format to bypass a dataset error.
