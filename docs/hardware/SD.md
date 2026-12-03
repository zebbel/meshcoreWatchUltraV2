# SD — removable storage

[Hardware reference](README.md) · [Task ownership](../TASKS.md) · [Source component](../../hardware/SD/) · [Public header](../../hardware/SD/include/SD.h)

Manages named ownership of the removable FAT filesystem and exclusive filesystem sessions on shared SPI2.

**Namespace:** `hardware::sd` · **Include:** `#include "SD.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Task-context named consumers; MeshCoreStorage is ordinary consumer |
| SPI2 | CS GPIO21, 10 MHz SD clock |
| Power/detect | ALDO1; XL9555 P1.2 active-low detect |
| Filesystem | /sdcard; 8 file handles; never automatically format |
| Task | None |

## Dependencies and control flow

```mermaid
flowchart TD
A["Consumer request"] --> M["First request powers and mounts"]
M --> S["Session locks SD / PM / Board gate"]
S --> F["Filesystem operations"]
F --> C["Close files and Session"]
C --> R["Release consumer"]
R --> L{"Last consumer?"}
L -->|Yes| O["Unmount and power off"]
L -->|No| M
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t request(const char *consumer)` | Named, unique ownership; first request mounts. Each accepted request needs one release. |
| `esp_err_t release(const char *consumer)` | Last release unmounts/powers off. Timeout before cleanup leaves ownership; cleanup consumes final request even on error. |
| `bool has_request(const char *consumer)` | Check named ownership. |
| `size_t get_consumer_count()` | Number of active named owners. |
| `State get_state()` | Cached state, not physical card probe. |
| `bool is_available()` | Probe card detect and latch observed removal. |
| `esp_err_t is_inserted(bool &inserted)` | Physical card detect read. |
| `esp_err_t get_card_info(CardInfo &info)` | Get card metadata; check result. |
| `void log_consumers()` | Diagnostic named-owner logging. |
| `explicit Session(const char *consumer, uint32_t timeout_ms = 10000)` | Acquire exclusive filesystem interval; requires existing request. |
| `~Session()` | RAII close; all FILE*/DIR* must be closed first. |
| `bool Session::ok() const` | Whether session lock acquired. |
| `esp_err_t Session::error() const` | Acquisition outcome. |
| `void Session::close()` | Release on same task; noncopyable session. |

## Public types and constants

`mount_point="/sdcard"`, `max_consumers=16`, `max_consumer_name=31` (bytes). `State : uint8_t`: off, mounting, mounted, unmounting, fault.

| Field(s) | Meaning |
| --- | --- |
| `CardInfo.capacity_bytes` | uint64_t total capacity in bytes. |
| `CardInfo.sector_size` | uint32_t bytes per sector. |
| `CardInfo.serial` | uint32_t card serial used for card-bound operations. |

## Operation, errors and power behavior

Lock order: recursive SD mutex, PM guard, Board gate, SDK bus. Same-task same-consumer nested sessions supported; no request/release inside a Session, cross-consumer nesting, waiting on another task or accessing another SPI peripheral. Keep sessions short. Terminal cleanup fault requires reboot; do not assume power is off. Card removal is not a request to mount or replace live MeshCore dataset; preserve original card serial for writes/reset. Do not format or manipulate MeshCore storage files through an application session.

## Usage

```cpp
// For an independent, explicitly authorized storage consumer only.
if (hardware::sd::request("MyApp") == ESP_OK) {
    {
        hardware::sd::Session session("MyApp");
        if (session.ok()) {
            // VFS operations here; close every handle before scope ends.
        }
    }
    auto result = hardware::sd::release("MyApp");
    // Check release result; inspect state/ownership on failure.
}
```


Historical design and validation: [SD.md](../SD.md).
