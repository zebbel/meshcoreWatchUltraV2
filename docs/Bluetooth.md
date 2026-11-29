# Bluetooth — shared NimBLE core and transport services

Milestone 3.9 — production cleanup after initial target verification on 2026-11-29. See D025 and D026. Remaining integration checks are listed below; the cleaned build has not yet been compiled or flashed.

## Lifecycle and API

After foundation NVS initialization, configure the shared device name (1–29 bytes) and optional six-digit passkey (zero selects random), then register every transport with unique consumer name and three distinct 128-bit UUIDs in BLE little-endian order. Registration copies names and UUIDs. A maximum of two slots is an initial implementation limit. Register/unregister and configure only while off; definitions remain across shutdown. No live GATT database changes. Register MeshCore first so its service UUID appears in legacy advertising; additional services appear in GATT discovery. Device name is in scan response. Only one connection.

`request(name)` activates a registered transport; the first request initializes NimBLE and starts its host task; asynchronous sync starts advertising. Success does not imply host sync, advertising, authentication or subscription. `release(name)` discards that transport's pending frames; last release stops/deinitializes the SDK. No caller may independently start/stop the SDK. Duplicate/unmatched calls fail. Failed teardown latches fault requiring restart. The core is not initialized unconditionally by hardware coordinator.

`get_status()` provides shared connection state, MTU, generation, active consumer count, authentication and active pairing PIN. `get_transport_status()` provides active/ready flags, queue occupancy and cumulative TX counters. A consumer's wake callback must have static lifetime, signal its task only, and never call Bluetooth APIs (it executes under internal synchronization, on either caller or host task). `receive()` and `send()` are nonblocking with respect to queue capacity; mutex acquisition can wait. Send success means accepted in queue, not receipt by phone. Each transport has twelve 260-byte frames in each direction (12,480 bytes total for two slots, excluding metadata/stack). Reject zero/oversized frames and frames exceeding MTU minus 3. RX writes use GATT write with response, TX notifications require authenticated bonded connection and subscription. Inactive service access rejected. Disconnect clears all connection-specific queues; release clears that consumer. TX is round robin via NimBLE event queue, retry transient congestion up to eight times with 30 ms one-shot ESP Timer fallback. Failure/submission counters observable by wake callback. Failure count also includes queued TX discarded on disconnect, unsubscribe or release. The consumer must discard its own buffered responses on a connection-generation change; the transport only controls frames already submitted to its queues. No delivery acknowledgement, no fragmentation. Application owns retry of rejected commands. No EventBus traffic or polling.

## Security and power

Accept new pairing whenever enabled. Display-only passkey, authentication, encryption, bonding, MITM, LE Secure Connections enabled; SDK persistent NVS bond storage. Fixed or random PIN supplied by config; production does not log PIN or save application PIN policy. The temporary verification PIN output has been removed; the future UI must use the active PIN status without logging credentials. Stable factory public address preferred. Existing bonds remain across restarts; stale peer repeat pairing deletes only that peer's bond. Keep current System configuration and SDK-managed PM; controller modem sleep mode 1 uses the main XTAL retained during light sleep. Full shutdown occurs on last release. Light-sleep eligibility on battery is verified; actual sleep residency is not measured.

## SDK configuration

`Bluetooth` requires ESP-IDF `bt`, NimBLE peripheral role, persistent bond storage, one connection, security and preferred MTU. `sdkconfig.defaults` adds these defaults. Existing `sdkconfig` overrides defaults; enable Bluetooth/NimBLE using menuconfig or apply the changed values to existing sdkconfig. Do not erase existing project settings or NVS. The tested SDK is ESP-IDF 6.1.1. Retain the runtime memory-pool allocation and modem sleep settings below.

## Lifecycle resource ownership

The host is started only on the first request. Last release blocks new transport operations, quiesces on the host queue, disables TX, stops and deletes the retry timer, removes queued TX work, stops advertising and terminates the connection. Wait for GAP disconnection before stopping NimBLE. Once the host task is parked, delete it, deinitialize the two application-owned NPL events (`tx_event` and `shutdown_event`), then deinitialize NimBLE. The same event cleanup applies to startup rollback before host launch. Check controller IDLE before startup and after deinit; uncertain cleanup latches a fault rather than attempting an unsafe restart. Retain bounded shutdown waits and checked task creation. No automatic reboot workaround, irreversible Bluetooth memory release, or assertion suppression.

## Tested SDK profile

```ini
CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL=y
CONFIG_BT_NIMBLE_MEMPOOL_RUNTIME_ALLOC=y
CONFIG_BT_NIMBLE_MEM_OPTIMIZATION=y
CONFIG_BT_CTRL_MODEM_SLEEP=y
CONFIG_BT_CTRL_MODEM_SLEEP_MODE_1=y
CONFIG_BT_CTRL_LPCLK_SEL_MAIN_XTAL=y
CONFIG_BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP=y
```

Keep System DFS (80–160 MHz), tickless idle, automatic light sleep, USB Serial/JTAG protection and the existing RTC clock. External 32 kHz clock wiring is unverified. Main XTAL remains powered in light sleep; no battery-current or lifetime claim is made. Existing sdkconfig must retain the tested settings; defaults do not override existing selections.

## Hardware verification record — 2026-11-29

- Initial build: app `b24cda0-dirty`, ESP-IDF 6.1.1. Fast/slow advertising, authenticated pairing, ATT MTU 517, independent A/B RX and notification submissions (handles 18 and 24), and independent B release/reactivation with unchanged connection generation observed. Oversized frame rejected. Bonded reconnection observed. Notification submission is not proof of exact peer receipt.
- First runtime restart crashed in controller HCI command handler (InstrFetchProhibited, PC=0). Fix2 added ordered teardown and host-task cleanup; it still intermittently crashed in HCI event allocation after restart. Runtime pool allocation exposed an outstanding-block assertion during deinit. Fix3 added missing explicit deinitialization of both application NPL events. The observed assertion and reboot did not recur in the two completed Fix3 cycles; the exact cause of every historical controller failure is not independently proven.
- Fix3 build at 12:48:40 (ELF `dabf0674a...`): two complete shutdown/restart/bonded reconnection cycles without MCU reboot; both services ready. Shutdown 40 ms, startup to advertising 30 ms in each cycle. Internal heap before initial startup 308055 B, after initial init 263887 B, after each stop 307603 B, after each restart 263991 B; largest block after each stop 200704 B and after each restart 188416 B. No cumulative loss between these two cycles, not a long-duration leak test. Three A echo submissions after cycle 2, no failed TX; B post-restart echo not confirmed in these logs.
- Modem sleep build at 12:58:35 (ELF `aa0471e8a...`): successful startup, previous BLE light-sleep warning absent, bonded connection and both A/B echo submissions successful. Initial free heap 308055 B, after init 263819 B. USB-connected PM snapshot `auto_ls=1 no_ls_acquired=1`, explicit no-sleep lock owned by USB Serial/JTAG; user reported `LS=1 lock=0` on battery. This confirms configuration and snapshot eligibility, not actual sleep entry or duration. USB reset at monitor start was reported as `USB_UART_CHIP_RESET`, not a Bluetooth panic.

## Production cleanup and deferred checks

The temporary `HardwareVerification.cpp` must be deleted from the checkout; the production hardware CMake file no longer builds it or defines `HARDWARE_VERIFICATION_ENABLED`. The guarded coordinator hooks may remain dormant for the next milestone. Verification-only commands, echo services, serial PIN output and PM lock dumps are not part of production. Detailed successful controller/event cleanup traces were removed from the drivers; actual cleanup, error logs, ownership logs, guards, status and counters remain intact. No automatic Bluetooth startup: actual consumers configure/register/request it in later integration.

Before updating GitHub, reconfigure/build/flash the cleaned tree and confirm normal foundation boot with no verification task or BLE advertising from the test harness. No target build of the cleanup has yet been performed. Deferred integration checks: exact smartphone echo payloads, inactive write rejection, maximum 258-byte payload, ordering and queue congestion, stop while advertising/immediately after request, three additional restart cycles including modem sleep, B echo after restart, disconnected advertising and actual sleep residency. Physical current measurement is unavailable to the user and is not required for this milestone. Real MeshCore companion compatibility remains a Stage 4 requirement. Next planned development: GPS (3.10), then TimeService (3.11), then MeshCore (4).
