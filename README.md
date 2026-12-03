# MeshCore Watch Ultra V2

Native ESP-IDF firmware for the LilyGO T-Watch Ultra (ESP32-S3). The original watch repository is a reference only. The V2 firmware is currently headless: MeshCore networking, persistent node data, the smartphone companion interface and time services run independently of a watch UI.

## Current milestone

**4.6 — Full MeshCore protocol engine and messaging** is implemented and published; the production-only cleanup baseline is [`84c696f`](https://github.com/zebbel/meshcoreWatchUltraV2/tree/84c696f475ba82f4d7773e550d80eee264352893). The ordinary pre-cleanup startup was observed on 2 December 2026 after 307 reported checks passed in the preceding integrated development build. The later 4.7 incremental target builds used the cleaned baseline. All first-party development-only sources and modes were removed from the published baseline.

**4.7 — Public application API** is implemented and target-accepted (40/40 checks across 4.7.1, 4.7.2, 4.7.3 and 4.7.5, including two RF checks). This clean production overlay removes the last temporary WatchUI consumer and its extra CMake dependencies. Final ordinary build/startup remains pending; 4.7 has not yet been published. The API provides combined status, bounded read-only recipient and inbox access, correlated commands, private/channel text submission and event hints. The UI will own predefined texts and recipient confirmation; the smartphone remains the administration tool. Watch-originated history synchronization (4.7.4) is deferred by user decision; existing incoming synchronization is unchanged. See [application API](docs/MeshCoreApplicationAPI.md), [production baseline](docs/MeshCoreProductionBaseline.md) and [roadmap](docs/ROADMAP.md). No graphical UI yet. Next milestone: 4.8 headless application regression, followed by GPS, power management, LVGL/display/touch and Watch UI.

## Build

Use ESP-IDF **6.1.1**, the existing ESP32-S3 configuration and both pinned Git submodules. From the project root:

```powershell
git submodule update --init --recursive
idf.py fullclean
idf.py -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Only the ordinary application entry point is built. WatchUI is an ordinary empty coordinator; no temporary consumer or alternate verification build is included. Keep the existing SDK settings, partition table, NVS identity and SD data. Do not erase flash or format the card. Initial checkout setup and development conventions: [DEVELOPMENT.md](docs/DEVELOPMENT.md). Pin and compatibility details: [MeshCorePort.md](docs/MeshCorePort.md).

## Architecture and documentation

- [Architecture](docs/ARCHITECTURE.md), [decisions](docs/DECISIONS.md), [roadmap](docs/ROADMAP.md).
- [Production baseline and historical evidence](docs/MeshCoreProductionBaseline.md).
- [Owner task](docs/MeshCoreTask.md), [native engine](docs/MeshCoreEngine.md), [companion](docs/MeshCoreCompanion.md), [protocol contract](docs/MeshCoreProtocolConformance.md), [storage](docs/MeshCoreStorage.md).
- Individual component references under `docs/` describe current behavior. Historical 4.6 reports and removed 4.6 development-only code remain available in the linked historical Git revision, not in the active source tree. The 4.7 target evidence is consolidated in the production baseline.

Companion protocol v14 is unconditional. The watch does not forward/repeat mesh packets. Current capacities are 400 contacts, 40 channels, 32 native packets, 1000 text messages, 64 binary records and 32 CLI records. Message history is RAM-only. A protocol capability is not proof of interoperability with every remote device; see the production baseline for remaining physical checks.
