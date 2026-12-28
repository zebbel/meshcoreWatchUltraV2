# SD — removable storage

[Manual home](../README.md) · [Section index](README.md)

[Task ownership](../TASKS.md) · [Source component](../../hardware/SD/) · [Public header](../../hardware/SD/include/SD.h)

Manages removable SD storage on shared SPI2. Supports named filesystem consumers and a mutually exclusive raw-sector owner. Raw mode does not mount FAT or register a VFS path.

**Namespace:** `hardware::sd` · **Include:** `#include "SD.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Task-context named filesystem consumers or one exclusive raw owner; MeshCoreStorage is an ordinary filesystem consumer |
| SPI2 | CS GPIO21, 10 MHz SD clock |
| Power/detect | ALDO1; XL9555 P1.2 active-low detect |
| Filesystem | /sdcard; 8 file handles; never automatically format |
| Task | None |

## Dependencies and control flow

```mermaid
flowchart TD
A["Filesystem request"] --> M["First request powers and mounts"]
M --> S["Session locks SD / PM / Board gate"]
S --> F["Filesystem operations"]
F --> C["Close files and Session"]
C --> R["Release consumer"]
R --> L{"Last consumer?"}
L -->|Yes| O["Unmount and power off"]
L -->|No| M
```

## Raw ownership

Raw mode is available only when the driver is off, with no filesystem consumers or active sessions. A successful request powers the card and attaches its SDSPI device without mounting FAT. Filesystem requests, sessions and additional raw requests are rejected until the raw owner releases it.

```mermaid
flowchart TD
O["Off; no consumers"] --> R["request_raw"]
R --> C["Power and initialize raw card"]
C --> I["Exclusive raw owner"]
I --> T["Read/write sectors; lock bus per chunk"]
T --> I
I --> S["Stop submissions and drain queued I/O"]
S --> L["release_raw"]
L --> P["Remove SD device and power off"]
P --> O
```

The shared SPI2 bus remains initialized by Board. Raw access releases the SD power-management lock and Board gate between chunks and retains the SD mutex for the full synchronous request. Other SPI peripherals can use the bus between chunks. The SD rail stays on for the duration of a raw request.

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t request(const char *consumer)` | Named, unique ownership; first request mounts. Each accepted request needs one release. |
| `esp_err_t release(const char *consumer)` | Last release unmounts/powers off. Timeout before cleanup leaves ownership; cleanup consumes final request even on error. |
| `bool has_request(const char *consumer)` | Check named filesystem ownership. |
| `size_t get_consumer_count()` | Number of active filesystem consumers; does not count the raw owner. |
| `State get_state()` | Cached state, not physical card probe. |
| `bool is_available()` | Filesystem availability; probes card detect while mounted, false in raw mode. |
| `esp_err_t is_inserted(bool &inserted)` | Physical card detect read; raw mode latches a removal or detect failure. |
| `esp_err_t get_card_info(CardInfo &info)` | Get mounted filesystem card metadata; check result. |
| `esp_err_t request_raw(const char *consumer, CardInfo &info)` | Acquire sole raw owner while off. Card information is returned only on success. |
| `esp_err_t release_raw(const char *consumer)` | Release matching raw owner, detach and power off. Caller must first stop submissions and drain queued I/O. |
| `esp_err_t read_sectors(const char *consumer, uint32_t sector, uint32_t count, void *buffer)` | Synchronous full-sector read for matching raw owner. |
| `esp_err_t write_sectors(const char *consumer, uint32_t sector, uint32_t count, const void *buffer)` | Synchronous full-sector write for matching raw owner; no write protection. |
| `explicit Session(const char *consumer, uint32_t timeout_ms = 10000)` | Acquire exclusive filesystem interval; requires existing request. |
| `~Session()` | RAII close; all FILE*/DIR* must be closed first. |
| `bool Session::ok() const` | Whether session lock acquired. |
| `esp_err_t Session::error() const` | Acquisition outcome. |
| `void Session::close()` | Release on same task; noncopyable session. |

## Public types and constants

`mount_point="/sdcard"`, `max_consumers=16`, `max_consumer_name=31` (bytes). `State : uint8_t`: off, mounting, mounted, unmounting, fault, raw. The mounting/unmounting transition states are also used for raw initialization/cleanup.

| Field(s) | Meaning |
| --- | --- |
| `CardInfo.capacity_bytes` | uint64_t total capacity in bytes. |
| `CardInfo.sector_size` | uint32_t bytes per sector. |
| `CardInfo.serial` | uint32_t card serial used for card-bound operations. |

## Operation, errors and power behavior

Lock order: recursive SD mutex, PM guard, Board gate, SDK bus. Same-task same-consumer nested sessions supported; no request/release inside a Session, cross-consumer nesting, waiting on another task or accessing another SPI peripheral. Keep sessions short. Terminal cleanup fault requires reboot; do not assume power is off. Card removal is not a request to mount or replace live MeshCore dataset; preserve original card serial for writes/reset. Do not format or manipulate MeshCore storage files through an application session.

### Raw I/O contract

- Task context only, after Board, AXP2101 and XL9555 initialization. Raw owner names follow the same naming rules as filesystem consumers but are not included in the filesystem registry.
- Only memory cards with valid positive capacity and 512-byte logical sectors are accepted. The caller must pass a non-null buffer covering the entire requested byte range (count × 512). Zero counts, invalid ranges and byte-size overflow are rejected before SD transfers.
- Reads use chunks of at most eight sectors (4096 bytes). Writes use one sector per SDK call to avoid the ESP-IDF 6.1.1 multi-block write error path masking an earlier failure. No erase, format, or local filesystem operations are performed in raw mode.
- Presence is checked before each transfer chunk. Observed removal, a detect error during raw ownership, an SD I/O failure, or a bus-acquisition failure after partial transfer latches State::fault and blocks further raw data access. A failed transfer can have completed a prefix; operations are not atomic.
- Release remains permitted for the matching raw owner after a latched I/O fault. If a failed write may still be programming the card, a present card must respond to its status command before cleanup. Detect/status errors at this point leave power and ownership intact so the caller can retry release. An absent card can be detached without further SD commands.
- A mutex or bus-acquisition timeout before cleanup leaves ownership intact. Once cleanup starts, the owner is consumed even on error. Uncertain resource cleanup latches a terminal fault and blocks both access modes until reboot.
- A raw owner must prevent new submissions and drain queued operations before calling release_raw; the SD mutex serializes active calls but does not manage external USB queues. Releasing raw mode does not automatically remount the filesystem. Higher-level storage owners must explicitly reacquire it and validate card identity before continuing. This driver does not manage USB, host filesystem caches, or MeshCore storage suspension.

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

### Raw access

An authorized raw-storage owner can read existing sectors without mounting FAT. This example does not write or modify the SD card.

```cpp
hardware::sd::CardInfo info{};
if (hardware::sd::request_raw("RawStorage", info) == ESP_OK) {
    alignas(4) uint8_t sector[512]{};
    auto result = hardware::sd::read_sectors("RawStorage", 0, 1, sector);
    // Inspect result before using sector.
    auto cleanup = hardware::sd::release_raw("RawStorage");
    // Check cleanup before returning the card to filesystem consumers.
}
```

The [USB storage service](../services/USBStorageService.md) is the exclusive raw consumer for the PC-facing USB drive. It checks the original MeshCore card identity, drains TinyUSB I/O before release, and never enables a local TinyUSB FAT mount.
