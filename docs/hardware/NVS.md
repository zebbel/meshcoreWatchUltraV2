# NVS — nonvolatile settings and identity

[Hardware reference](README.md) · [Task ownership](../TASKS.md) · [Source component](../../hardware/NVS/) · [Public header](../../hardware/NVS/include/NVS.h)

Wraps ESP-IDF NVS partitions/namespaces with checked task-context reads/writes, explicit commit and handle cleanup.

**Namespace:** `hardware::nvs` · **Include:** `#include "NVS.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Main foundation init; callers own handles/namespaces |
| Storage | ESP-IDF nonvolatile key/value partition |
| Task | None |

## Dependencies and control flow

```mermaid
flowchart TD
M["Main foundation"] --> N["NVS init"]
A["Authorized owner"] --> O["Open namespace"]
O --> R["Read or write"]
R --> C["Commit writes"]
C --> X["Close handle"]
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Foundation initialization; never automatically erase NVS. |
| `esp_err_t init_partition(const char *partition)` | Initialize named partition. |
| `esp_err_t open(const char *name, Access access, Handle &handle)` | Open default partition namespace; handle id must initially be zero. |
| `esp_err_t open_partition(const char *partition, const char *name, Access access, Handle &handle)` | Open named partition namespace; handle id must initially be zero. |
| `esp_err_t read_blob(const Handle &handle, const char *key, void *value, size_t *length)` | Read binary value; length is in/out; check SDK status. |
| `esp_err_t write_blob(const Handle &handle, const char *key, const void *value, size_t length)` | Stage binary value. |
| `esp_err_t read_string(const Handle &handle, const char *key, char *value, size_t *length)` | Read string with length/capacity in/out. |
| `esp_err_t write_string(const Handle &handle, const char *key, const char *value)` | Stage NUL-terminated string. |
| `esp_err_t erase(const Handle &handle, const char *key)` | Stage removal of one owned key. |
| `esp_err_t commit(const Handle &handle)` | Persist pending changes; check outcome. |
| `void close(Handle &handle)` | Release caller-owned handle, reset id to zero. |
| `bool is_not_found(esp_err_t error)` | True only for ESP_ERR_NVS_NOT_FOUND, not general I/O failure. |

## Public types and constants

`Access : uint8_t`: read_only, read_write. `Handle { uint32_t id=0; }` wraps the SDK handle; caller owns its lifetime.
## Operation, errors and power behavior

Preserve unrelated namespaces. MeshCore owns identity, device preferences and reset intent; BLE owns security records and `bleownership` ledger; PMU owns gauge marker. Never regenerate identity on ambiguous read error or expose secrets. Application data must use its own agreed namespace and storage design; no new persistent schema introduced by documentation. Message inbox is volatile. No ISR use or implicit successful commit.

## Usage

For node settings use MeshCore public APIs. Do not open or modify MeshCore identity or BLE security records from application code. See [Storage](../meshcore/Storage.md).


Historical design and validation: [NVS.md](../NVS.md).
