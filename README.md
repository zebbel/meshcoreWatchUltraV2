# MeshCore Watch Ultra V2

Native ESP-IDF firmware for the LilyGO T-Watch Ultra (ESP32-S3). The original watch repository is a reference only. The V2 firmware is currently headless: MeshCore networking, persistent node data, the smartphone companion interface and time services run independently of a watch UI.

## Current milestone

**4.6 — Full MeshCore protocol engine and messaging** is implemented and published by the user at [`5695b019`](https://github.com/zebbel/meshcoreWatchUltraV2/tree/5695b01905db77ff5b207dec6352834bdf696a5f). The final ordinary startup was observed on 2 December 2026 after 307 reported checks passed in the preceding integrated development build. This cleanup removes all project-owned test and verification sources, build modes and injection hooks; its own target rebuild remains to be performed. No protocol, persistent data format or hardware configuration changes are intended.

The next development milestone is **4.7 — Public application API**, followed by 4.8 headless regression, Stage 5 GPS, Stage 6 power management, Stage 7 LVGL/display/touch and Stage 8 Watch UI.

## Build

Use ESP-IDF **6.1.1**, the existing ESP32-S3 configuration and both pinned Git submodules. From the project root:

```powershell
git submodule update --init --recursive
idf.py fullclean
idf.py -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Only the ordinary application entry point is built. Keep the existing SDK settings, partition table, NVS identity and SD data. Do not erase flash or format the card. Initial checkout setup and development conventions: [DEVELOPMENT.md](docs/DEVELOPMENT.md). Pin and compatibility details: [MeshCorePort.md](docs/MeshCorePort.md).

## Architecture and documentation

- [Architecture](docs/ARCHITECTURE.md), [decisions](docs/DECISIONS.md), [roadmap](docs/ROADMAP.md).
- [Production baseline and historical evidence](docs/MeshCoreProductionBaseline.md).
- [Owner task](docs/MeshCoreTask.md), [native engine](docs/MeshCoreEngine.md), [companion](docs/MeshCoreCompanion.md), [protocol contract](docs/MeshCoreProtocolConformance.md), [storage](docs/MeshCoreStorage.md).
- Individual component references under `docs/` describe current behavior. Superseded milestone reports and removed development-only code remain available in the linked historical Git revision, not in the active source tree.

Companion protocol v14 is unconditional. The watch does not forward/repeat mesh packets. Current capacities are 400 contacts, 40 channels, 32 native packets, 1000 text messages, 64 binary records and 32 CLI records. Message history is RAM-only. A protocol capability is not proof of interoperability with every remote device; see the production baseline for remaining physical checks.
