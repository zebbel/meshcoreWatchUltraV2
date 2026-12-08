# Stage 11 — Integrated native code cleanup

Baseline: `e98a667692d7c2f9fdcfee5af0dbec40a9bbe295` (main). MeshCore pin remains `a2921870ce519bc05db29e1a8aa6d717ba19624c` (v1.19.0). ESP-IDF 6.1.1, LVGL 9.5.0 and companion protocol v14 remain unchanged.

The user approved one implementation pass, complete removal of retired diagnostic infrastructure, preservation of documented public APIs other than those retired diagnostics, no host tests and no publication. Source delivery only; native build and physical watch acceptance pending. No firmware version increment.

## Changes and audit disposition

| Audit | Result |
|---|---|
| 01 | Removed seven commented SD logs without re-enabling them. |
| 02–03 | Removed unused companion settings copies, private arguments and unnecessary `maybe_unused` annotations. Mutable settings transactions retained. |
| 04 | Removed unused internal `inbound_count`, `mark_companion_synced_locked`, `tx_terminal`, `copy_rgb565_wire`. |
| 05 | Narrowed shared includes in CompanionWire, EngineInternal and OwnerInternal; moved directly required headers to callers. Native build must confirm SDK/upstream transitive dependencies. |
| 06–07 | Shared firmware and board identification in `NativeIdentity.h`. CLI now reports the existing advertised `native-v2/4.6.7c`, not its stale `4.6.6`; no version increment. |
| 08 | Removed CO5300 transfer timing counters/timestamps and LVGL refresh profiling/reporting. Retained DMA completion, TE timeout/recovery, display fallbacks and CPU boost locks. |
| 09 | Removed retired wrist logging switch, snapshot reporter and associated state/comparisons. Retained BHI FIFO interrupts, cached status, wake and application event behavior. |
| 10 | Removed retired PowerService diagnostic snapshot and manual PM-lock dump, associated dependencies; all real interlocks and lock operations retained. |
| 11 | Removed unused SD consumer logging API; ownership and error reporting remain. |
| 12–14 | Shared equivalent path validation, little-endian wire/storage integer operations and padded text in `NativeWire.h`. Retained unknown-route sentinel handling, explicit bounds and byte formats; hardware and upstream codec behavior not rewritten. |
| 15 | Shared owner preference transaction with preflight, save, RAM update only on success and wipe. Timezone and boot-latched BLE name behavior unchanged. |
| 16 | Shared simple CLI integer-setting operations and simplified fixed GPS status strings. Retained commands, remote restriction ordering, value bounds and response text (except canonical version string). |
| 17 | Shared companion push frame validation/copy and data-push cleanup; flags, session checks and individual drop/error counters retained. |
| 18 | Shared BLE transmit path with explicit generation checking for session-specific sends. Preserve public send APIs, locks, MTU and queue checks, notification wake. |
| 19 | Centralized message page capacity (16) while keeping the existing public name and inbox alias. |
| 20 | Derive upstream `MAX_GROUP_CHANNELS` from storage configuration (40), alongside existing contact capacity (510); same class layout and configure dependency. |
| 21 | Retained upstream StaticPoolPacketManager registration: exact pinned dependency/link verification with the native toolchain is not available here. Do not remove upstream sources merely because native text search has no caller. |
| 22 | Retained existing idle/session reset behavior and security wipes; no speculative session-lifecycle change. |
| 23 | Retained operational owner statistics and stack-watermark reporting. |
| 24 | Copy only selected touch reports under the existing critical section, preserving latest/overflow/more and drain-all behavior; initialize local result before entering lock. |
| 25 | GPS publication retains first snapshot before events; second snapshot copy only if event-drop counters change. Main remains sole writer. |
| 26 | Shared TimeService RTC write and range handling, preserving retry and validity transitions. |
| 27 | Retained distinct RTC/UBX calendar and CompanionPlatformBridge source-quality rules; broader calendar consolidation deferred rather than assuming equivalent validation. |
| 28 | Retained I2C device registration and ownership sequences; no new abstraction. |
| 29 | Removed unsupported no-PM SD fallback; production System already requires PM. Explicit compile guard and actual SD PM lock/unlock retained. |
| 30–31 | Retained contact/message algorithms and bounded repositories; no speculative index, layout or capacity redesign. |
| 32–33 | Retained documented application and recovery interfaces and board pin map. Retired diagnostic APIs are the explicit approved exception. |
| 34 | Compacted straightforward return blocks and split selected dense statement chains. No blanket minification; safety/protocol sequences and some long expressions remain. |
| 35 | Updated active development policy and diagnostic documentation. Historical verification remains explicitly historical. Links to the removed Stage 10 handover point to its published historical revision, rather than restoring the removed file. |

## Protected behavior

No changes to user-owned `watch_ui/application/`, generated EEZ files, third-party libraries, dependency pins, SDK configuration, partition layout, Stage 9.6 power settings, PMU recovery, NVS/SD record formats, identity/bonds, capacity values or BLE connection timing. Removed diagnostic interfaces: CO5300 `get_transfer_stats`, WatchUI `set_wrist_diagnostics`/`log_wrist_status`, PowerService `get_diagnostics`/`dump_pm_locks`, SD `log_consumers`. Operational state snapshots, failures, safety checks, wake paths and error logs remain.

## Static verification and limitations

The six baseline source directory trees were reconstructed and matched against the published GitHub tree (line-ending normalization). Source references were inspected for removed and renamed helpers. All 76 native C/C++ translation units retain their existing source registrations (including the eight user-owned application files through `sources.cmake`). Three component CMake files changed for dependency cleanup and capacity centralization; no new translation units or deletions. The shared helpers are headers in the existing exported MeshCoreStorage include directory. Formatting-only transformations preserve the checked source token sequence. No host tests, simulated hardware, SDK stubs or test runners were created or run. `git diff --check` and archive integrity checks are static checks, not a native build or functionality result.

The target ESP-IDF toolchain is unavailable in this environment. No claim of successful compilation/link, physical functionality, measured RAM/flash reduction or power saving is made. Removing retired profiling eliminates its timer reads and counters, but actual timing/current benefit is unmeasured. The source line count need not decrease when dense multi-statement code is made readable. Broader optimizations requiring real linker or runtime evidence remain intentionally out of scope.

## Install and native acceptance

Extract the Stage 11 ZIP over the existing `e98a667` checkout, preserving any local changes before extraction. No files need deletion. Run `idf.py reconfigure`, then `idf.py build`, and after a successful build `idf.py flash monitor`. Do not erase NVS, format SD or update submodules. No host-side tests.

Verify on the watch:

- Normal startup, storage load, identity, existing contacts/channels and bonds; no retired diagnostic output.
- Private and channel message TX/RX, delivery/ACK, BLE reconnect without new pairing, telemetry and contact list.
- CLI `ver` (existing advertised 4.6.7c), `board`, `get name`, `gps`, `gps fix`, timezone and custom BLE-name readback; existing commands, error replies and permissions.
- Display refresh and screen transitions, wrist/touch/gesture/button wake and sleep; no display tearing or DMA fault regressions.
- GPS acquisition and RTC synchronization as available; SD read/write and persistence; reboot on USB and battery; USB connect/disconnect and standalone charger; battery-only shutdown and external-power veto.

Record native build and actual watch outcomes before publishing. Retain the unconfirmed specialized tests from [Validation](Validation.md) unless explicitly deferred. No GitHub write or version increment authorized.


## Native build corrections — 2026-12-08

The first native build failed because MeshCoreTask.cpp included FreeRTOS semaphore and task headers before FreeRTOS.h. Restore the required header order; the user’s subsequent build reached final linking. The second build failed with unresolved EventBus symbols (init, loop, publish, stats, subscribe). The Stage 11 EventBus.cpp contains the definitions and the published baseline CMakeLists.txt registers EventBus.cpp explicitly. The exact local registration/archive discrepancy is not established by the build log. Re-deliver the complete unchanged Stage 11 EventBus implementation and the verified baseline component registration, along with the corrected MeshCoreTask.cpp. No runtime logic or configuration changes in this repair. Reconfigure and build; if still unresolved, inspect build/compile_commands.json for EventBus.cpp and the EventBus archive and final linker response file. No native build performed by assistant; no host tests or GitHub publication.
