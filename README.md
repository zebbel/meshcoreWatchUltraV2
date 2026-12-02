# MeshCore Watch Ultra V2

Native ESP-IDF firmware for the LilyGO T-Watch Ultra (ESP32-S3, SX1262). This is the new project; the original MeshCore Watch project is a reference, not a patch target.

## Current development checkpoint — 4.6.7e

4.6.7b–d have been hardware verified within the agreed practical integration scope: 307 reported target checks, zero failures, and user-confirmed display of three local test messages exactly once in the official smartphone app. The final ordinary production-build startup gate is **pending**. This is a development checkpoint, not a release.

**Current authoritative instructions:** [4.6.7e consolidated baseline and production acceptance](docs/MeshCoreProductionBaseline.md). This checkpoint supersedes outdated candidate-only build instructions, milestone statuses, advertised protocol v7, and older capacity figures in historical documentation. Historical documents are retained rather than rewritten.

From the project root in ESP-IDF v6.1.1, with the tested SDK settings and pinned submodules already present:

```powershell
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=OFF -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 -D CMAKE_EXPORT_COMPILE_COMMANDS=ON reconfigure
idf.py build
python tools/check_production_build.py
idf.py flash monitor
```

Run the audit after a successful build; do not flash if it fails. The audit is read-only and uses Python's standard library and ESP-IDF's toolchain `nm`. It does not install dependencies, update submodules, erase NVS or write an SD card. For an alternate build directory use `--build-dir`. See the consolidated baseline for acceptance instructions and limitations.

## Documentation

- Current status, build policy, ownership, protocol/storage contract and roadmap: [MeshCoreProductionBaseline.md](docs/MeshCoreProductionBaseline.md).
- Historical design and decisions: [ARCHITECTURE.md](docs/ARCHITECTURE.md), [DECISIONS.md](docs/DECISIONS.md), [ROADMAP.md](docs/ROADMAP.md), [DEVELOPMENT.md](docs/DEVELOPMENT.md).
- Refactoring plan and implemented organization: [MeshCoreRefactoringPlan.md](docs/MeshCoreRefactoringPlan.md), [MeshCoreRestructuring.md](docs/MeshCoreRestructuring.md).
- Protocol, storage and engine details: [MeshCoreProductionV14.md](docs/MeshCoreProductionV14.md), [MeshCoreProtocolConformance.md](docs/MeshCoreProtocolConformance.md), [MeshCoreStorage.md](docs/MeshCoreStorage.md), [MeshCoreEngine.md](docs/MeshCoreEngine.md), [MeshCoreTask.md](docs/MeshCoreTask.md).
- Regression implementation and historical results: [Part 1](docs/MeshCoreIntegratedRegression.md), [Part 2](docs/MeshCoreLiveIntegration.md), [Part 3](docs/MeshCoreFinalIntegration.md).

No release, commit, push or publication is authorized by this milestone. Review the current baseline before developing the public application API in 4.7.
