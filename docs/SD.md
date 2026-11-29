# SD — milestone 3.7

Baseline: meshcoreWatchUltraV2 main, inspected tree 7d9bff4b7f17853d6588d1669b6e362a651ccdb3. ESP-IDF 6.1.1. Source prepared; target compilation and physical verification pending.

## Agreed design

Generic hardware component, no MeshCore data policy. Explicit named request/release; first successful request powers ALDO1 and mounts FAT at `/sdcard`, last release unmounts and powers off. Fixed registry of 16 unique case-sensitive names up to 31 bytes. Duplicate requests and unmatched releases return `ESP_ERR_INVALID_STATE` and log the name. No hidden request in Session. Count is derived from registry. No formatting, backup policy, events, task, polling, inactivity timer or automatic remount. A long-lived request keeps the card powered and mounted but does not keep the CPU awake. Consumers own integrity, format and recovery. No unconditional hardware initialization change.

## API and ownership

Use a constant logical component name. Every successful request must be balanced by exactly one release, even after observed removal. A failed request grants no ownership. `has_request`, `get_consumer_count`, `log_consumers`, `get_state`, `is_available`, `is_inserted`, `get_card_info` provide diagnostics. `get_state` is atomic cached lifecycle state; presence queries probe XL9555 and may latch removal. Names are not credentials. Standard VFS bypass cannot be enforced by this driver; consumers must obey the contract.

```cpp
constexpr const char *owner = "MeshCore";
// At component startup:
// auto err = hardware::sd::request(owner); // handle failure
// During file access:
{
    hardware::sd::Session session(owner);
    if (session.ok()) {
        // fopen, fread/fwrite, fflush/fsync as needed, fclose.
        // Close ALL FILE* and DIR* before leaving scope.
    }
}
// At component shutdown:
// hardware::sd::release(owner); // handle error
```

Static recursive SD mutex protects registry, mount lifetime and filesystem sessions. Session timeout defaults to 10 seconds for mutex and Board gate acquisition (not a bound on I2C or file I/O). Lifecycle acquisition has separate 10-second waits for SD mutex and Board gate. Only same-task, same-consumer nested sessions allowed. Other tasks wait; lifecycle calls inside an active session are rejected. Do not wait on another task or call another SPI driver while inside a session. Sessions must close on the originating task. All API calls require initialized Board/PMU/XL9555 and task context.

## SPI and power

Use existing SPI2, GPIO21, 10 MHz SD clock (V1 starting value, not verified in V2), eight file handles. No change to radio driver or SPI settings. Conservative initial approach: outermost session holds Board SPI gate for all file operations; mount/unmount also acquire it. Lock order SD mutex -> PM lock -> Board gate -> SDK bus lock. Keep sessions short; radio can be delayed during SD activity. Transaction-level arbitration deferred until SDK behavior and physical coexistence are verified. Preserve V1 GPIO21 reservation handoff on unmount, restore deselected CS before power-off. ESP-IDF SDSPI mount attaches to the existing bus; never free or reinitialize SPI2. Temporary no-light-sleep PM lock during bus ownership only; idle mounted state has no permanent PM lock.

## Failure policy

No card / failed mount: no consumer added; attempt cleanup. Observed removal invalidates sessions and further requests until all consumers release; no automatic insertion handling. Card-detect I2C error fails the current probe without treating it as removal. Removal between probes or during I/O cannot be prevented; callers must check all I/O results, including close. No guarantee that rapid removal/reinsertion between probes is detectable. After successful cleanup, a new request can mount another card; consumers must revalidate their data and identity. Last release consumes ownership once cleanup starts, even if cleanup fails; timeout before cleanup retains ownership. If unmount or power-off fails, latch terminal fault and require reboot; do not retry an uncertain SDK descriptor or cut power after failed unmount. If a release returns an error, inspect `has_request` to determine whether retry is applicable. Mount helper rollback relies on ESP-IDF's cleanup contract. No automatic formatting or recovery of application records.

## Temporary target verification

Replace `hardware/hardware/HardwareVerification.cpp` and its CMakeLists with the delivered files. Existing guarded coordinator remains unchanged. Use a backed-up FAT card with no `/sdcard/mcw_v2_verify` directory. The verification creates a fresh private directory and removes only its own files; existing directory causes the file test to skip. Radio runs receive-only with existing profile. Observe duplicate/unmatched rejection, nested and unregistered sessions, two owners, write/read/append/rename/delete, last release and remount. Expected deliberate error logs for rejected API misuse. A persistent request remains after initial tests, with a five-second verification-only filesystem check; remove card to exercise observed fault and release. Reboot with card reinserted or absent; inspect radio RX and POWER key logs. Check disconnected light sleep and wake on hardware; periodic verification deadlines are not production behavior. Separate cross-task stress and sustained radio/SD workload testing still required (the supplied verification uses Main only). Delete HardwareVerification.cpp, reconfigure and rebuild to remove temporary checks and dependencies. The final MeshCore consumer will declare its own SD dependency.

No target toolchain or hardware was available when preparing the delivery. Build, GPIO ownership, SDK cleanup, SD clock, light sleep and RF coexistence require verification. No GitHub writes or release.
