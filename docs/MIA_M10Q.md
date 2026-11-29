# MIA_M10Q — GPS hardware, milestone 3.10

Status: implementation prepared against `zebbel/meshcoreWatchUltraV2`, main tree `2c3f444664d6fe37cdb364b3d2070e2a25f64b6e`. Initial ESP-IDF target build and UBX transport verification passed; remaining acquisition and lifecycle tests deferred at user request. Cleanup prepared for user publication. No TimeService or MeshCore policy changes.

## Hardware and power

| Item | Implementation |
|---|---|
| Receiver | u-blox MIA-M10Q, M10 native UBX |
| ESP32 UART | UART1, 38,400 baud, 8N1, no flow control, XTAL clock |
| Pins | `board::pins::gps_tx` (43, ESP32 TX), `gps_rx` (44, ESP32 RX); GPIO13 PPS reserved, unused |
| Main GNSS rail | `axp2101::Rail::gps` (BLDO1); use existing PMU API |
| Backup | Leave existing backup supply and retained receiver data untouched |
| Runtime owner | Dedicated GPS worker, pinned to core 1 so UART interrupt allocation/free occur on the same core |
| Off | No UART driver, no running GPS worker, main GNSS rail disabled, no GPS PM lock |

Board and PMU already define the required pins and rail. No modification to their implementations, Bluetooth, SDK configuration, global power policy, RTC or system time. USB Serial/JTAG remains the console.

The first owner creates the task; the task enables the rail, opens UART and configures the receiver. The last owner signals stop, joins the worker and releases it after acknowledged cleanup. During acquisition and active navigation the worker holds `ESP_PM_NO_LIGHT_SLEEP` (`gps_uart`) to prevent UART data loss at light-sleep wake. DFS remains enabled. The PM guard is released after UART cleanup, floating the UART pins and switching off the GPS rail. This is a conservative first implementation, not a claim of optimal GNSS power. Continuous tracking therefore keeps ESP32 light sleep inhibited; future GNSS power optimization is separate. No permanent PM lock, PPS interrupt, or synthetic wake source. No backup-rail reset, cold-start command or persistent configuration write.

## API

`hardware/MIA_M10Q/include/MIA_M10Q.h`, namespace `hardware::gps`.

```cpp
if (gps::request("TimeService") == ESP_OK) {
    // Ownership is accepted; asynchronously wait for a valid current UTC or a
    // consumer-owned monotonic deadline. Query gps::get_snapshot() in Main.
    // Release on success, timeout or failure (even when receiver startup fails).
}
```

- `request(name)` and `release(name)` use copied names, max 31 characters, capacity 8 owners. Task context only, after Startup readiness. Duplicate request and unmatched release return `ESP_ERR_INVALID_STATE`; invalid names return `ESP_ERR_INVALID_ARG`; capacity/task allocation failures return `ESP_ERR_NO_MEM`. Additional owners share the current session without reinitializing the receiver. Requests during stopping/fault are rejected. No implicit ownership transfer or timer-based owner expiry.
- First request returns once ownership and the worker are created; receiver configuration and acquisition are asynchronous. Inspect `get_snapshot().state`, `last_error`, `configured`, and data validity rather than treating `ESP_OK` as a fix. `release` of a non-final owner leaves hardware running. Final release may block for bounded worker cleanup (5 s acknowledgement, up to 0.5 s parking); never invoke from ISR or an EventBus dispatcher callback. A failed cleanup or timeout retains the last ownership; retry release, not request. Failed startup/stream processing attempts safe resource cleanup automatically and reports a fault; all owners still have to release. Task is parked until joined, avoiding reuse of unconfirmed SDK state. A cleanup failure is reported separately, and cleanup can be retried by the final owner; do not pretend hardware is off.
- `has_request(name)` and `get_snapshot()` are synchronized. The latter is a cached value copy, no hardware access. A session generation increments on first request; stale position/time data remain available in RAM across stop/restart but are never current until new valid observations. No NVS writes.

`State`: `off`, `starting`, `acquiring` (configuration acknowledged, no currently valid position or UTC), `running` (at least one valid current sample), `stopping`, `fault`. Configuration acknowledgement alone is not proof of streaming. `pvt_frames`, error counters and timestamps make stream behavior observable. `power_known` distinguishes PMU errors from a successful rail transition; direct readback belongs to verification. The `GPS` task blocks on the UART event queue; Main is woken through the existing Scheduler when a PVT snapshot or state is updated. No periodic EventBus broadcasts or new event types; consumers pull the snapshot. Discrete fix notifications can be added when actual consumers require them (existing EventBus policy). No fixed Main-loop polling or acquisition scheduler in the driver.

## Protocol

Reference: u-blox M10 SPG 5.10 interface description (UBX-21035062 R03), sections 3.10.5, 3.15.11 and configuration items; MIA-M10Q integration manual UBX-21028173. ESP-IDF v6.1.1 ESP32-S3 UART and sleep APIs.

- Fixed bounded UBX byte parser, sync B5 62, little-endian lengths, checksum validation, 256-byte maximum payload. Ignore NMEA/noise and unsupported frames; discard oversized/corrupt frames, resynchronize; reset parser on UART frame/parity/overflow errors. No heap allocation by parser or per-frame data.
- Send one `UBX-CFG-VALSET` (06 8A), version 0, RAM layer 1 only. Enable UART1 UBX output (`0x10740001=1`); disable NMEA output (`0x10740002=0`); measurement interval `0x30210001=1000`, navigation ratio `0x30210002=1`, UART1 NAV-PVT output `0x20910007=1`. Existing other UBX message settings, GNSS constellation settings and baud rate are not reset. No persistent BBR/flash changes. Startup assumes the documented 38,400 baud and UBX input enabled; other stored profiles may fail configuration, which is reported instead of guessing baud or factory resetting.
- Require matching `UBX-ACK-ACK` for CFG-VALSET; reject NAK. At most three sends, two seconds per ACK deadline, then fault. After ACK require well-formed 92-byte `NAV-PVT` (01 07), with a 3 s stream watchdog. No-fix PVT is a valid transport observation, not an acquisition failure. A lack of valid fix or UTC alone never powers off the receiver; the owner decides the acquisition deadline. Initial startup and approximately 1 Hz output verified on target; restart remains unverified.

## Position and time

Current position requires GNSS 2D/3D/combined fix, `gnssFixOK`, `invalidLlh` clear and bounded coordinates. Latitude/longitude use degrees × 10^7; altitude MSL and accuracy in mm; altitude is usable only with 3D/combined fix. Ground speed is mm/s and course of motion degrees × 10^5; heading is not a compass heading and can be unreliable when stationary. Accuracy estimates and satellite count are available. Zero coordinates/altitude are not a missing-value sentinel. No fabricated position on loss of fix.

UTC validity is independent of GNSS position: `validDate`, `validTime` and `fullyResolved`, calendar checks, 2000–2099 RTC range. Normalize signed fractional nanoseconds into Unix seconds plus 0–999,999,999 ns. Skip the POSIX-unrepresentable leap-second observation (second=60), and wait for the next valid observation. Expose optional `confirmedAvail`, `confirmedDate`, `confirmedTime` and `tAcc` quality indicators; the TimeService must decide whether to trust receiver-declared time, including confirmation, uncertainty and freshness, before updating either clock. `received_at_us` is local monotonic end-of-frame receipt, not PPS or exact measurement time. Receiver `tAcc` does not include serial latency; high-precision PPS synchronization is out of scope.

On invalid PVT, stop, fault or age ≥3 s, relevant `current` flags clear; cached last valid values remain `available` and retain their original monotonic receipt times. `latest_fix`, `satellites_used`, raw navigation epoch and `last_pvt_us` describe the latest session, separately from cached valid position/time. Consumers must check current versus historical values explicitly. MeshCore decides acceptable position age. No automatic RTC or system-clock update.

## Consumer policy (future integration)

TimeService requests GPS only when an external UTC update is needed, waits for acceptable time or its own deadline, then releases. The ordinary 15-minute RTC comparison does not request GPS. GNSS synchronization interval, quality threshold, timeout, retry/backoff and smartphone preference are service-level decisions, not implemented in the hardware driver. MeshCore requests position on demand or uses an acceptable cached position; no continuous GPS by default. A future live tracking/navigation component owns its continuous request until tracking/navigation ends. Overlapping owners keep the rail on until the last release. No tracking component is implemented here.

## Verification

The current manual `hardware/hardware/HardwareVerification.cpp` builds and runs automatically whenever present (D027 revised). Run `idf.py reconfigure` and `idf.py build flash monitor`. Start the watch, unplug USB and take it outside on battery. Allow 15 minutes for initial acquisition plus five seconds off and up to 60 seconds for restart; allow about 17 minutes total before reconnecting. The test shuts down GPS after the last release. No current measurement equipment, SD, BLE or clock writes are needed.

The verification checks ownership, power rail, UBX stream, independent time and position, acquisition times, accuracy, satellites, counters, cached data, UART/PM guard cleanup and restart. Missing fix/time is NOT VERIFIED, not a pass. It stores a bounded text transcript in RAM and checkpoints a versioned blob at `gps_verify/report` in the existing NVS partition, at meaningful transitions and at most roughly once per minute for periodic progress. The final report is committed and replayed every 30 seconds; after a reset a matching run ID is restored and replayed without starting GPS. Interrupted runs are labeled as such. Save errors are logged; no promise of reset survival if NVS writes fail. Only the verification namespace/key is written. To repeat, increment `report_run_id` in HardwareVerification.cpp, rebuild and flash; the same key is replaced. Coordinates are stored locally; redact them before sharing if desired. Raw PM lock dumps remain live-only; the persistent report records the GPS guard flag, cleanup checks and PMU readback. Replays use a verification-only deadline, with no production driver changes. Keep the file in GitHub; move it out locally and reconfigure only when a production build without verification is wanted.

Development checks: native C++17 UBX protocol test compiled with warnings-as-errors and ASan/UBSan; validated exact volatile configuration payload/checksum, independent UTC/position, signed fields, valid zero coordinates, 2D/invalidLLH, Gregorian date validation, signed nanosecond normalization, leap-second rejection, corrupt/oversize frame recovery, noise/back-to-back frames and strict PVT length. Test harness not included in the repository or ZIP. ESP-IDF toolchain and watch not available in delivery environment; receiver fixes, task and resource cleanup, memory/PM behavior, BLE coexistence and hardware restart remain unverified. No source publication performed. User log at 14:30 on 2026-11-29 confirmed ESP-IDF build, foundation, ownership checks, UART1, CFG-VALSET ACK, 40 PVT frames with zero reported errors, active GPS PM guard and rail. Initial heap 352471 B, active 347043 B. Offline variant target build and NVS recovery passed: user log at 14:47 shows run 1 INTERRUPTED, with the checkpoint ending after two consumer requests. Reset cause is unknown. This is not evidence of valid UTC, position, or GPS shutdown. User deferred further GPS tests.

## Cleanup and deferred verification

Removed successful UART startup and configuration acknowledgement traces from MIA_M10Q.cpp; retain ownership logs, fault reporting, all snapshot counters and functional code. UbxProtocol.cpp and public API unchanged. Retain the offline verification source and automatic source-presence CMake integration (D027). No changes to the report run ID or replay behavior: a saved interrupted report is replayed rather than automatically restarted. Increment report_run_id when deliberately repeating the test. For a build without manual verification, move the source outside the component locally and reconfigure; retain it in GitHub. Final cleanup target build, valid UTC/position, shutdown/restart, PM lock release and coexistence checks remain open. No GitHub write performed.
