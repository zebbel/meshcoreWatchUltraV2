# Development history and evidence

[Documentation home](../README.md) · [Validation](Validation.md)

The current manual is organized by subsystem. Original flat documents remain in their original locations to preserve existing links and detailed engineering decisions; they are legacy design/validation records, not the primary current reference. Historical notes may describe implementation states or test plans that were later superseded. No historical test has been reclassified as passed. Source of truth for runtime is the published Stage 7 commit and its actual headers.

## Milestones and decisions

- [Current milestone summary and validation](Validation.md)
- [Original roadmap](../ROADMAP.md) and [decision log](../DECISIONS.md), with acceptance update at the top.
- [Previous architecture](Architecture-stage7.md), archived locally.
- [Previous README](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/README.md) and [previous development guide](https://github.com/zebbel/meshcoreWatchUltraV2/blob/ac206a8d4c77d1401f24616ac5170b930ec51e45/docs/DEVELOPMENT.md), preserved by immutable baseline links.
- [MeshCore production baseline / target evidence](../MeshCoreProductionBaseline.md).

## Historical technical records (original paths)

| Area | Records |
| --- | --- |
| Core | [Startup](../STARTUP.md), [Scheduler](../SCHEDULER.md), [EventBus](../EVENTBUS.md) |
| Hardware | [Board](../BOARD.md), [AXP2101](../AXP2101.md), [XL9555](../XL9555.md), [CO5300](../CO5300.md), [CST9217](../CST9217.md), [Buttons](../Buttons.md), [BHI260AP](../BHI260AP.md), [SX1262](../SX1262.md), [Bluetooth](../Bluetooth.md), [MIA-M10Q](../MIA_M10Q.md), [PCF85063A](../PCF85063A.md), [SD](../SD.md), [NVS](../NVS.md) |
| MeshCore | [Task](../MeshCoreTask.md), [Port](../MeshCorePort.md), [RadioAdapter](../RadioAdapter.md), [Engine](../MeshCoreEngine.md), [Storage](../MeshCoreStorage.md), [Messaging](../MeshCoreMessaging.md), [Inbox](../MeshCoreInbox.md), [Sync](../MeshCoreSync.md), [Application API](../MeshCoreApplicationAPI.md), [Companion](../MeshCoreCompanion.md), [Protocol conformance](../MeshCoreProtocolConformance.md), [Advanced](../MeshCoreAdvanced.md), [Data plane](../MeshCoreDataPlane.md), [Remote CLI](../MeshCoreRemoteCLI.md), [Local services](../MeshCoreLocalServices.md), [Reset lifecycle](../MeshCoreResetLifecycle.md) |
| Services and UI | [TimeService](../TimeService.md), [GPSService](../GPSService.md), [PowerService](../PowerService.md), [WatchUI](../WatchUI.md), [LvglPort](../LvglPort.md) |
| Dependencies | [Submodule integration](../Submodules.md), [Bosch verification](../BHI260AP.md) |

The current hardware/API pages link to corresponding historical records for more implementation detail. Current build guide supersedes old manual submodule setup for normal builds. Old test plans are not required development gates. No original files need deleting to install the new docs.
