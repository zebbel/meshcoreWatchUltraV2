# Stage 8.7 — framework regression and safe cleanup

[Documentation index](../README.md) · [Application guide](ApplicationDevelopment.md) · [Architecture](../ARCHITECTURE.md) · [Task flow](../TASKS.md) · [Living specification](../WATCH_UI_STAGE8.md)

**Baseline:** `zebbel/meshcoreWatchUltraV2`, `main`, `4344224b1d76176d501568650ba50fbcbdb2ebf3` (`Initial application`), verified 4 December 2026. **Status:** Stage 8.6 accepted and user-published; Stage 8.7 documentation/cleanup and host regression delivered; user-published at `fc186d49424d32ec77d71ddf090280c0aed02afa`; obsolete source deletion verified; native cleanup build not separately confirmed. This is not a new firmware feature or release.

## What the framework now provides

| Public header (WatchUI component unless stated) | Reference | Contract |
|---|---|---|
| `WatchApplication.h` | [Application guide](ApplicationDevelopment.md) | Three required application hooks: init, on_event, on_timer; no tick. |
| `Display.h` | [Display](WatchUI.md) | Deferred wake/sleep/brightness, status, optional applied transition observer. |
| `Input.h` | [Input](Input.md) | Source gates, offscreen touch scan, wake-contact policy, gesture and BOOT configuration, optional reconciled activity callback, explicit activity update, opt-in wrist diagnostics. |
| `UIEvents.h` | [Events](Events.md), [Bluetooth](BluetoothEvents.md) | Typed bounded subscriptions, stats, global first then captured visible-screen recipient; direct raw input arbitration. |
| `Timer.h` | [Timers](Timers.md) | 32 shared owner-scoped timers; Always, DisplayAwake, ScreenVisible (screen-only); no catch-up. |
| `Screen.h`, `Navigation.h` | [Screens](Screens.md) | Static registration, lifecycle, screen timers/subscriptions, deferred selection, separate visibility. |
| `watch_ui.h` | [WatchUI](WatchUI.md) | Main initialization/bridge, owner query, explicit EEZ binding refresh, settings compatibility include. |
| `application/include/WatchSettings.h` | [Application guide](ApplicationDevelopment.md) | User-owned volatile desired settings; current startup default explicitly set by DisplayPolicy. |
| `LvglPort.h` | [LvglPort](LvglPort.md), [EEZ](EEZ.md) | Owner-only rendering infrastructure, not an ordinary application wake mechanism. |

Use the existing application classes, not the framework internals, to implement ordinary behavior. Hardware and service snapshots are authoritative; optional events can be dropped/coalesced. Handle errors on all requests. Do not use direct lower-level I/O from the wrong owner. Display sleep, CPU light sleep and system shutdown remain independent. Stage 8.8 will provide a practical user-directed example; the framework documentation is finalized first.

## Repository cleanup audit

The published Git tree returned 314 tracked blobs and 3 pinned Git submodules. All 35 CMake manifest/helper files were inspected; the 79 tracked C/C++ translation units were compared with the explicit build source names. The only unnamed translation unit is the intentionally uncompiled, comment-only `watch_ui/watch_ui/WatchApplication.cpp`. This is a manifest/source inventory, not a whole-program unused-symbol analysis; SDK and submodule internals are not included. Do not remove things merely because the minimal default app does not use them.

| Item | Disposition | Reason |
|---|---|---|
| `watch_ui/watch_ui/WatchApplication.cpp` | Remove locally | Three comments, no definitions; omitted from CMake, replaced by user `application/Application.cpp`. |
| `watch_ui/watch_ui/include/WatchApplication.h` | Keep | Declares actual three framework application entry points. |
| `watch_ui/application/include/WatchSettings.h` | Keep unchanged | Public compatibility surface and user-owned settings. The published initializer `000` is zero and rejected by the setter; default policy explicitly sets 5000 ms. |
| `core/EventBus/include/events/UIEvents.h` | Keep for now | Empty placeholder included by public core `Events.h`. Removing a public include path without auditing downstream callers is not needed for this cleanup. It is distinct from the actual WatchUI `UIEvents.h`. |
| Main/Charging/Pairing classes, optional event/timer/gesture and diagnostic APIs | Keep | Intentional extension points needed for Stage 8.8 and diagnostic access; no requirement that current application exercise each one. |
| EEZ designer, project UI state, generated C/headers/fonts/images and `.eez-project-build` | Keep | User-owned editor/export state; generated build inputs were explicitly listed during the 8.7 audit; automatic discovery supersedes that list in the subsequent EEZ build fix. No speculative cleanup. |
| SDK config/defaults, dependency lock, CMake helpers, `.gitmodules`, licenses, pinned submodules | Keep | Build reproducibility, dependency initialization and licensing. |
| Historical design/validation records | Keep | Needed to preserve decisions and distinguish previous proposals from current evidence. |

The source changes only update a stale compile-time documentation path in `watch_ui.cpp` and a historical comment in `TimerPool.h`. No changed normal runtime logic or data format. Documentation fixes include the old flat `LvglPort.md` link, obsolete wrist-wake status, published settings initializer, stage status and task flow. Current WatchUI Markdown pages and top-level docs were checked for relative link targets against the published tree; the obsolete flat LVGL link was identified and replaced. This was not an exhaustive audit of every historical external link.

## Install the overlay and remove the obsolete file

Extract the complete-source overlay into the repository root at the verified Stage 8.6 checkout; preserve overlapping local edits first. ZIP extraction cannot delete a file already in your checkout. Review the obsolete source, then remove exactly that file locally:

```bash
git rm -- watch_ui/watch_ui/WatchApplication.cpp
idf.py reconfigure
idf.py build
idf.py flash monitor
```

`git rm` stages the local removal; it does not commit or publish. If the file contains user work, do not delete it until it is reconciled. The archive excludes the obsolete file. Do not delete the similarly named header, `Application.cpp`, `DisplayPolicy.cpp`, or generated sources. Do not erase NVS or SD. Verify ordinary startup; no new functional test mode. Publish only by user instruction/action.

## Internal regression results

Ran on the published source reconstructed from prior complete-file overlays with blob hash comparisons; published user `WatchSettings.h` and event/PowerService header contents reconciled to their exact current blobs. The two comment/diagnostic-only changes and deletion were applied before rerunning. Host GCC C++17 with `-Wall -Wextra -Werror -pedantic` and `-fsanitize=undefined -fno-sanitize-recover=all`. Compiled/linked the real WatchUI owner, EventBridge, ScreenManager, TimerManager, core EventBus, and actual application/screen sources in the default run. Used deterministic single-thread mocked RTOS/task scheduling, clock, GPIO/sensor and other cached driver interfaces, panel, LVGL and generated loader; no native driver I/O, native LVGL rendering, real parallel execution or actual RTOS timing. Second executable replaced the application, not the framework; did not link the default policy. Tests ran outside firmware; no test-only production code or extra build mode.

| Test | Result | Scope |
|---|---:|---|
| Model suite | 8,207 assertions passed | Real TimerPool, EventQueue, BootClassifier (2,000 seeded randomized holds), TouchTracker, GestureRecognizer. Capacity/replacement, visibility/recovery, no catch-up, FIFO overflow/coalescing/recipient removal, discontinuity, four gesture types. |
| Default application owner | 274 assertions / 31 wait checkpoints passed | Startup brightness, 5 s timeout, wrist-only awake semantics, consumed wake touch, held-contact timeout protection, USB hold/invalid sample/disconnect, BOOT/POWER, settings validation/deferred apply, independent wrist/step enable, shutdown/recovery, injected show fault. 8 mock shows, 9 sleeps (including fault cleanup), 1 mock native click. |
| Replacement application owner | 150 assertions / 13 wait checkpoints passed | Dark boot, no implicit wake despite USB/input, screen selection while asleep, mock fade, global-first event delivery and consumption, stale recipient prevention, screen/global independent timer ID, Always timer asleep, correlated shutdown/recovery. 3 mock shows, 2 sleeps. |
| Strict compile/link and UBSan | Passed (both executables) | Actual active WatchUI/controller/bridge/screen/timer/Core EventBus with mocked dependencies; no sanitizer report. |
| Manifest audit | Passed | 79 tracked C/C++ source files, 78 named by manifests; remove the sole comment-only source. |

Total 8,631 assertions counting the identical model suite once; the model suite was repeated in each executable. Assertion counts include fixture invariants and repeated checks, not independent physical trials. Both executables returned success. The earlier Stage 8.6 target build and user acceptance remain separate evidence.

## Native acceptance and remaining limits

The user's Stage 8.6 ESP-IDF 6.1.1 log (4 December 2026, 18:03:53, `d7adbf3-dirty`, ELF `1d94d8af8`) shows successful startup, 40% display, 288 contacts/2 channels, LoRa/BLE ready, BHI260AP with both FIFO IRQs and sensors 67/52. After BLE free internal RAM 194887 B, largest 122880 B, free PSRAM 7676232 B. The user confirmed ordinary functionality after requested display sleep/wake, touch/buttons and USB tests. No reported regression; no claim that every possible interaction was physically exercised.

No ESP-IDF toolchain was available for a new native cleanup build in this host environment. Rebuild normally after local deletion. Physical gesture accuracy, step/other IMU axes, extended RF behavior, real task scheduling/stack high-water and measured sleep current/residency remain unverified where deferred. Stage 9 will measure CPU wake rates/sources and power, particularly both BHI FIFO IRQs, before optimizing. Preserve reliable wake, reception, BLE and shutdown. No native test results are invented.

## Next: Stage 8.8 — reference watch application

The user describes desired behavior, then the agreed reference application is implemented in `watch_ui/application/`, using existing public mechanisms and individual screen classes. Explain source and callback flow after each increment. Preserve EEZ exports; discuss genuinely missing framework features before extending the framework. No behavior is assumed or implemented by this documentation stage. Stage 9 follows Stage 8.8.
