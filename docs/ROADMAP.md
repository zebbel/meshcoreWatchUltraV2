# Development roadmap

**Current milestone:** 1 — Project foundation.  
**Baseline:** New ESP-IDF project exists in `zebbel/meshcoreWatchUltraV2`, branch `main`. No foundation implementation or build result has been established by this documentation.

Work on one milestone at a time. Agree requirements before implementing that milestone. Keep every completed milestone buildable and test on hardware where appropriate. Update this file with actual results, not expected outcomes.

| Stage | Status | Scope | Exit criteria |
|---|---|---|---|
| 1. Foundation | Next | Minimal project skeleton, layer coordinators, build configuration, docs | Clean ESP32-S3 build; flash/serial confirms all layer init paths; no legacy dependencies |
| 2. Core | Pending | Typed EventBus, bounded queues, startup barrier, dispatch and idle behavior | Fan-out, ordering, overflow, cross-task publication and startup tests; no busy-spin |
| 3. Hardware | Pending | Integrate individual drivers with consistent public APIs, hardware events, error handling | Per-peripheral smoke tests; safe power/bus ownership; optional failure isolation |
| 4. MeshCore | Pending | Dedicated unpinned task, protocol, LoRa, storage, BLE companion | Radio RX/TX, companion communication, persistence and headless operation verified |
| 5. Background services | Pending | GPS task, time, position sync, notifications | GPS acquisition/retry and RTC/time/position behavior verified; task ownership tests |
| 6. Power management | Pending | CPU scaling, guards, wake sources, light sleep | Sleep/wake and current measurements; GPS, BLE and radio regression tests |
| 7. UI foundation | Pending | Dedicated UI task, LVGL rendering, generated EEZ screens, touch integration | Display initialization, input, full refresh and safe pause/resume verified; no Flow |
| 8. Watch UI | Pending | Navigation, clock, battery, GPS/BLE indicators, charging, pairing, settings and inactivity | Screen behavior and wake/pairing scenarios verified; full regression pass |

## Milestone 1 checklist

- [x] New repository and initial ESP-IDF project created by user; repository tree verified.
- [x] Foundation architecture agreed in discussion.
- [ ] Add these four documents to `docs/` in the new repository.
- [ ] Establish root CMake component discovery for the five layers.
- [ ] Replace generated empty C entry point with minimal C++ `main.cpp` in the new project.
- [ ] Create only the layer coordinator components and their public `init()`/`loop()` APIs.
- [ ] Provide safe minimal runtime idle behavior; no unbounded spinning.
- [ ] Set necessary ESP32-S3 baseline configuration; avoid premature hardware/library dependencies.
- [ ] Build with ESP-IDF v6.1.1.
- [ ] Flash and verify serial startup if authorized by user on local hardware.
- [ ] Record build and test results; review before progressing.

The EventBus and startup barrier are milestone 2, not required as fully functional implementations in milestone 1. Empty directory placeholders are optional; Git tracks files, not empty directories. Do not copy the existing firmware wholesale.

## Test record

| Date | Milestone | Test | Result |
|---|---|---|---|
| — | — | No implementation tests recorded yet | Pending |

## Release gate

No commit, push, merge, pull request or publication by the assistant without explicit authorization. Before an authorized release, agree the version, run relevant regression tests and report limitations. Keep the original repository untouched.
