# USBStorageService — USB Mass Storage

[Manual home](../README.md) · [Services](README.md) · [Source](../../services/USBStorageService/) · [Public header](../../services/USBStorageService/include/USBStorageService.h)

**Namespace:** `services::usb_storage_service` · **Include:** `#include "USBStorageService.h"`

The service exposes the SD card to a PC as a writable USB mass-storage device while MeshCore is suspended. The ESP32-S3's internal USB PHY is shared by the native Serial/JTAG controller and USB OTG; the service switches between them without a watch restart. Display, touch, charging, time, activity and GPS are not suspended by this service.

## Interface

| Function | Contract |
| --- | --- |
| `init()`, `loop()` | Main owns the coordinator. `loop()` runs after PowerService. |
| `request_start()` | Task-safe; accepts a manual start only when the latest status allows it. Main rechecks all prerequisites. |
| `request_stop()` | Task-safe; safe-eject the PC drive first. Cancels settings or MeshCore preparation, stops storage or retries a recoverable fault after checking the card. |
| `report_settings_saved(request, result)` | Task-safe; WatchUI acknowledges the matching settings preparation request after saving and releasing SD access. |
| `set_auto_enabled(bool)` | Task-safe, defaults to false. An automatic policy may be applied after watch preferences are loaded. Setting it false does not interrupt an active storage session. |
| `get_status()` | Task-safe, cached copy; `revision` changes on status changes. |

The start and stop return values indicate request acceptance, not operation completion. The WatchUI event `EventType::UsbStorageStatusChanged` carries a revision hint in a coalesced latest-value slot; subscribe on the screen and read `get_status()` in the owner callback. Refresh also on screen entry, wake and overflow. No screen polling timer is needed. The USB settings screen supports manual activation and a persisted automatic policy (off by default). WatchUI applies the policy only after a successful settings load; a charger without a PC connection does not activate storage.

## Lifecycle and status

```mermaid
flowchart TD
    A["serial: native USB"] -->|Ready PC / request| S["saving_settings: WatchUI saves/releases SD"]
    S -->|Matching successful result| B["preparing: suspend MeshCore"]
    S -->|Failure / cancellation / timeout| A
    B -->|Quiescent; card known| C["starting: exclusive raw SD, OTG, MSC"]
    C -->|Host configured| D["storage: PC owns SD"]
    C -->|Failure / stop / timeout| E["stopping: detach, drain and teardown"]
    D -->|Eject then stop / VBUS absent / I/O fault| E
    B -->|Cancellation| F["resuming: restore MeshCore"]
    E -->|Transport clean; original card verified by MeshCore| F
    F -->|Recovery completed| A
    B -->|Recovery failed| G["fault: report; no unsafe restart"]
    E -->|Cleanup or I/O error| G
    F -->|Verification / recovery failed| G
    G -->|Explicit safe retry when allowed| E
    G -->|Explicit resume retry when allowed| F
```

- `can_start`: Serial/JTAG phase, positive PMU VBUS evidence, native USB host connected, MeshCore ready with its original dataset/card, no shutdown/recovery or USB lifecycle transaction. An accepted start first requests WatchUI settings preparation, then freezes MeshCore admission only on success; separate 30 s settings and drain deadlines apply.
- `host_connected`: selected-controller host observation; the native observation is retained during handoff until TinyUSB reports enumeration. `enumerated`: TinyUSB configured by the host, separate from VBUS. A 10 s enumeration timeout after USB startup rolls back.
- `serial_mode`: transport has restored the internal PHY to native Serial/JTAG; does not prove that the PC has rediscovered its COM port. `raw_owned`: last completed transport job's SD ownership snapshot. During a transition these are not completion/authorization tokens.
- `error`: first coordinator/operation error for the session; `recovery_error`: cleanup/resume error; `io_error`: first raw block I/O error, even if the host cached the write. `retry_available` identifies an explicit safe retry path. `unexpected_disconnect` records PMU-confirmed VBUS absence during preparation or storage.

No automatic retry of a failed start. A connection is eligible for at most one automatic attempt until corroborated VBUS absence is observed. A manual stop on a connected cable suppresses automatic re-entry even if the native port re-enumerates. A charger alone lacks the native USB host observation, and neither USB bus suspend nor DETACHED independently establishes physical unplug. The PMU sample/IRQ policy is reused; uncertain or stale input can delay disconnect recognition. Very rapid replug without observed absence does not re-arm automatic start.

## SD ownership and transfer safety

1. Suspend MeshCore via [MeshCorePower](../../meshcore/meshcore/include/MeshCorePower.h), then wait for USB purpose, quiescent phase and successful preparation. The original MeshCore dataset stays in RAM; RF and BLE are stopped.
2. Request exclusive [raw SD access](../hardware/SD.md). Compare raw card serial with the parked store before presenting a LUN. Validate 512-byte sectors and capacity. The raw driver retains its normal SPI2 arbitration and fault policy.
3. Register a writable generic block device with esp_tinyusb 3.0.1. MSC buffer 4096 bytes, asynchronous I/O, automatic mounting disabled, formatting disabled. No local FAT/VFS mount is created by TinyUSB. The block callbacks validate aligned in-bounds requests and latch the first I/O error; later I/O is refused after a fault.
4. On stop, disconnect the USB device. After the host-visible detach interval, defer storage deletion to the USB task so SCSI callbacks cannot borrow a freed LUN. The pinned library unmaps and drains all accepted asynchronous I/O; after deletion succeeds, park its task at a safe point and uninstall the device stack and MSC driver. The 250 ms detach interval is not a substitute for the drain.
5. Delete the OTG PHY, restore native Serial/JTAG routing using the ESP32-S3 SDK HAL, and release raw SD ownership. The native console remains the boot console; USB CDC is not enabled. The native route uses the same HAL selection as the SDK Serial/JTAG PHY path without retaining an OTG clock/BBPLL reference in normal battery operation.
6. Only after transport cleanup and raw release, request MeshCore resume. Its store remounts without formatting and verifies the original card serial before recovering RF/BLE. Faults cannot trigger a forced reset, blind remount or arbitrary rail cutoff.

Both manual and automatic starts enter `saving_settings` with a nonzero request ID. WatchUI subscribes globally to USB status and overflow, saves dirty watch preferences on its existing owner task, releases any held settings SD request, and reports the result for that ID. A failed save, rejected prerequisite, cancellation or 30 s timeout returns to Serial/JTAG without suspending MeshCore. Stale results cannot authorize another start. Watch settings edits are rejected during settings preparation, MeshCore preparation and USB startup so they cannot invalidate a successful save before handoff. During suspension settings cannot be read or saved through the local SD filesystem. The coordinator uses the existing Main loop and cached status, a temporary 8192-byte CPU1 transition task at priority 4 for potentially blocking SDK work, the SDK USB task and its 6144-byte asynchronous MSC worker. System's existing tracked VBUS sleep lock is held across preparation, active USB and teardown, independently of USB bus suspend. It is released once the transition finishes or there is a reported fault with no raw ownership or unresolved PHY/I/O work. No permanent application USB worker or periodic USB polling task is added.

## Safe exit and recovery

Safely eject the drive on the PC, then request stop on the watch. This is necessary because the pinned MSC driver does not expose a distinct safe-eject notification with automatic mount disabled. Do not interpret DETACHED or SCSI sync alone as permission to remount.

If the cable is removed unexpectedly, disable MSC, drain accepted writes, restore native Serial/JTAG and attempt normal MeshCore recovery if I/O and cleanup succeeded. The firmware cannot recover writes still cached on the PC or prove that a prematurely disconnected FAT filesystem is intact. Any raw I/O error leaves MeshCore suspended after cleanup, requiring explicit confirmation/retry after checking the SD card. A failed raw release retains ownership when the SD driver reports raw state; retry only through the service. Card verification failure remains parked for explicit retry. Uncertain stack/deletion failure retains ownership and blocks remount. A transition that does not complete within 30 s reports a timeout while awaiting its actual result; it is not forcefully terminated.

Native USB re-enumeration with the same cable connected, available task stack/heap, actual transfers and repeated switch cycles must be checked on the target. During MSC the native console is unavailable; the service status remains accessible to the watch UI.
