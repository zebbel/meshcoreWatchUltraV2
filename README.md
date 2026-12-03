# MeshCore Watch Ultra V2

Native ESP-IDF firmware for the LilyGO T-Watch Ultra (ESP32-S3). The original watch repository is a reference only. The V2 firmware separates MeshCore networking, persistent node data, the smartphone companion interface and time services from the watch UI. Combined Stage 6.6/6.7 integrates the user EEZ export; target graphical acceptance confirmed.

## Current milestone

**4.6 — Full MeshCore protocol engine and messaging** is implemented and published; the production-only cleanup baseline is [`84c696f`](https://github.com/zebbel/meshcoreWatchUltraV2/tree/84c696f475ba82f4d7773e550d80eee264352893). The ordinary pre-cleanup startup was observed on 2 December 2026 after 307 reported checks passed in the preceding integrated development build. The later 4.7 incremental target builds used the cleaned baseline. All first-party development-only sources and modes were removed from the published baseline.

**4.7 — Public application API** is implemented and target-accepted (40/40 checks across 4.7.1, 4.7.2, 4.7.3 and 4.7.5, including two RF checks). The clean 4.7 source is user-published at [`bce0a6a`](https://github.com/zebbel/meshcoreWatchUltraV2/tree/bce0a6a30b6bc3ca048f40108b1dfdb9aaabe8b5); the final ordinary startup log has not been supplied. The API provides combined status, bounded read-only recipient and inbox access, correlated commands, private/channel text submission and event hints. The UI will own predefined texts and recipient confirmation; the smartphone remains the administration tool. Watch-originated history synchronization (4.7.4) is deferred by user decision; existing incoming synchronization is unchanged. See [application API](docs/MeshCoreApplicationAPI.md), [production baseline](docs/MeshCoreProductionBaseline.md) and [roadmap](docs/ROADMAP.md). No graphical UI yet. The user skipped 4.8 headless regression and closed Stage 4 for development. Stage 5.1 introduces [GPSService](docs/GPSService.md) with disabled, periodic and continuous acquisition; ordinary startup confirmed on 3 December 2026. Stage 5.2 adds a public position cache, age/validity, temporary acquisition requests and compact GPS events; ordinary target startup confirmed. Stage 5.3 adds persistent GPS enable/interval settings, companion custom variables and authenticated local CLI control; ordinary target startup confirmed. Stage 5.4 integrates the GPSService cache with explicitly requested MeshCore advertisements, signed self-advert export and authorized telemetry. Current owner source/sharing settings govern position selection, with no fallback from GPS to manual coordinates. Application GPS is disabled by default; TimeService remains independent. Stage 5.4 ordinary target startup confirmed (2.288 s, same measured memory as 5.3); Stage 5 user-published at `838a2d3`. Physical GNSS, phone controls, persistence and RF checks deferred by user due to reception constraints. No automatic advertisements.

**6 — Display, touch and LVGL integration** now precedes Stage 7 system power management. User owns EEZ design and UI logic. Designer and firmware LVGL versions agreed at **9.5.0**; Flow disabled, `watch_ui/designer/` and `watch_ui/generated/` user-maintained. User-published preparation baseline `08286ec`. 6.1 adds [CO5300](docs/CO5300.md) with the pinned Espressif 2.2.0 driver, dedicated SPI3, normal controller sleep and ALDO2 retained. 6.1 startup and warning cleanup confirmed, user-published at `8381773`. 6.2 introduces [CST9217](docs/CST9217.md) native touch with interrupt-driven reports, wake-only default, and reset-required sleep when touch wake is disabled. 6.2 and 6.3 are user-published. 6.4 [BHI260AP](docs/BHI260AP.md) native firmware boot and default wrist/step virtual sensor enable confirmed; physical motion testing deferred by user. Stage 6.5 [LVGL port](docs/LvglPort.md) adds the official managed LVGL 9.5.0, single 50-row PSRAM partial buffer and dynamic PSRAM allocations, initialized with rendering suspended; native build/startup confirmed on 3 December 2026 and user-published at `208ec611`. Combined 6.6/6.7 introduces the [WatchUI owner and EEZ integration](docs/WatchUI.md): startup display on, 16 KiB internal stack, 100 ms awake application tick, touch/button/wrist wake, 10 s inactivity, VBUS hold, unmodified generated sources. Native build and visual acceptance confirmed on 3 December 2026; user-published at `5a81bc4`. User application logic remains for Stage 8.

**7 — System power management:** [PowerService](docs/PowerService.md) adds Main-owned coordinated shutdown, 30 s MeshCore drain, POWER confirmation hints, hardware 10 s cutoff configuration, battery-only interlocks, owner recovery and on-demand power diagnostics. Retain the current 80–160 MHz/automatic light-sleep policy; measurements and physical shutdown/restart/USB tests remain pending. This is a local implementation, not a released or target-accepted baseline.

## Build

Use ESP-IDF **6.1.1**, the existing ESP32-S3 configuration and three pinned Git submodules (MeshCore, Monocypher and Bosch SensorAPI). Enable IDF Component Manager to resolve the pinned CO5300 and LVGL registry dependencies. From the project root:

```powershell
git submodule update --init --recursive
idf.py fullclean
idf.py reconfigure
idf.py build
idf.py flash monitor
```

Only the ordinary application entry point is built. Enable the three Montserrat fonts in the existing sdkconfig as described in [WatchUI](docs/WatchUI.md) before the combined Stage 6 build. The WatchUI task initializes and owns LVGL after Startup; no temporary consumer or alternate verification build is included. Keep the existing SDK settings, partition table, NVS identity and SD data. Do not erase flash or format the card. Initial checkout setup and development conventions: [DEVELOPMENT.md](docs/DEVELOPMENT.md). Pin and compatibility details: [MeshCorePort.md](docs/MeshCorePort.md).

## Architecture and documentation

- [Architecture](docs/ARCHITECTURE.md), [decisions](docs/DECISIONS.md), [roadmap](docs/ROADMAP.md).
- [Production baseline and historical evidence](docs/MeshCoreProductionBaseline.md).
- [Owner task](docs/MeshCoreTask.md), [native engine](docs/MeshCoreEngine.md), [companion](docs/MeshCoreCompanion.md), [protocol contract](docs/MeshCoreProtocolConformance.md), [storage](docs/MeshCoreStorage.md).
- Individual component references under `docs/` describe current behavior. Historical 4.6 reports and removed 4.6 development-only code remain available in the linked historical Git revision, not in the active source tree. The 4.7 target evidence is consolidated in the production baseline.

Companion protocol v14 is unconditional. The watch does not forward/repeat mesh packets. Current capacities are 400 contacts, 40 channels, 32 native packets, 1000 text messages, 64 binary records and 32 CLI records. Message history is RAM-only. A protocol capability is not proof of interoperability with every remote device; see the production baseline for remaining physical checks.
