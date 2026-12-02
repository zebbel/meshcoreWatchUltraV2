# NVS

ESP-IDF nonvolatile key/value storage, initialized by the hardware foundation. Public operations provide task-context namespace access, checked reads/writes, explicit commit and handle cleanup. Distinguish missing records from malformed or failed reads. Never erase the partition automatically. Preserve namespaces and unrelated keys.

MeshCore owns `meshcore/identity` (96 bytes), `meshcore/deviceprefs` (6 bytes) and `meshcore/reset_pending` (5-byte reset intent). BLE owns security records plus `bleownership/scope` and `bleownership/peers`. PMU owns its hardware configuration marker. Application message history is not persisted. An SDK or filesystem failure must not silently regenerate an existing identity. Old historical development report keys, if present on an existing device, are not touched by source cleanup. See [MeshCoreStorage](MeshCoreStorage.md) and [MeshCoreResetLifecycle](MeshCoreResetLifecycle.md).
