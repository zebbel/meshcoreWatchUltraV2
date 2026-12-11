# Automatic repeater contact cleanup

Baseline: `ef9e51a75b14ab0200bcfbed26ec5c586cc5daf5`. Uses existing `ContactRecord.lastmod` (local contact modification/last-heard approximation). No new contact field, table, task, independent timer, SD consumer or protocol version.

## Settings and CLI

Both fields belong to `meshcore::NodeSettings` and persist in `/sdcard/meshCore/settings.bin` v5 (v1–v4 load with defaults; no forced migration write on load). The two LE32 fields follow the v4 GPS enabled/interval. The contact file remains unchanged. Retention defaults to 0 (off), range 1–31536000 seconds when enabled. Scan interval defaults to 43200 seconds (12h), range 60–31536000 seconds. Back up the SD dataset before installation; older firmware cannot read v5 settings after a save.

Authenticated local CLI examples:

```text
get repeater.retention
set repeater.retention 7d
set repeater.retention off
set repeater.retention 0
get repeater.cleanup.interval
set repeater.cleanup.interval 12h
set repeater.cleanup.interval 1m
```

Durations accept strict unsigned integer seconds or s/m/h/d suffixes. Invalid, out-of-range, fractional, negative and overflowing values are rejected. Interval zero/off is invalid. Readback is seconds (disabled retention prints `0 (off)`). Commands cannot be executed through RF remote CLI. CLI OK means accepted by the owner; settings use existing dirty-file batching (normally ten minutes), not an immediate durable write. Graceful shutdown/reboot uses the existing flush path.

## Application API

```cpp
#include "MeshCoreApp.h"

meshcore::NodeSettings settings{};
if (meshcore::get_settings(settings)) {
    // Read settings.repeater_retention_seconds and
    // settings.repeater_cleanup_interval_seconds.
}
const auto retention_result = meshcore::set_repeater_retention(7 * 86400);
const auto interval_result = meshcore::set_repeater_cleanup_interval(12 * 3600);
// Both return queue acceptance, not execution/durability.
```

Call setters from an ordinary application action, handle queue rejection, then read the current snapshot on `MeshCoreDataChanged` or screen activation. Inspect `get_storage_status()` for operation revision/result and dirty state. The field-specific commands merge with current owner settings, unlike updating a stale whole NodeSettings copy. No generated EEZ files or screen layout changes; the user can wire the two public setters into the UI.

## Runtime policy

The owner evaluates cleanup after initial successful dataset load and when either configuration value changes. A disabled retention cancels the pending deadline. After each completed scan the next monotonic deadline is the configured interval from scan completion. The scan does not require the display or BLE to be awake. RF busy/IRQ/TX or invalid UTC defers for 60 seconds; coordinated shutdown/lifecycle interlocks suppress cleanup until normal operation resumes. No SD access is performed just to scan. A reverse traversal of the live dense contact list deletes only records with type `ADV_TYPE_REPEATER`, nonzero local `lastmod` strictly earlier than valid UTC, and age strictly greater than retention. Equal age, missing/future timestamp and non-repeater records are retained. The existing native erase path handles active connection/request cleanup, and store deletion marks contacts dirty and advances the revision. No favorite exception (all expired repeaters, as requested). Ordinary auto-add/discovery can re-add a repeater. Application change events and existing best-effort 0x8F full-public-key removal notifications are used. A large batch can exceed the existing 32-entry discovery queue, or a BLE session can be disconnected; the authoritative device contact list remains correct, and a client can refresh its list. In-progress contact streams detect revision changes using the existing behavior.

`lastmod` is not a dedicated RF last-heard timestamp: contact imports, edits and path reset may change it, and not every authenticated response updates it. These limitations are accepted to retain the contact format and existing upstream semantics. A wrong but accepted forward UTC correction can also make records appear old; validate the watch clock before enabling. Do not expect continuous expiration at the exact age threshold: the interval and deferrals determine when a scan runs. There is no separate blacklist or modification of historical messages.

## Native acceptance (pending)

Back up the SD dataset and use a test dataset when enabling destructive cleanup. No host tests.

1. Build/flash; existing v4 settings, identity, contacts, channels and GPS preferences load; default retention is off, interval 43200.
2. CLI readback and range validation: `off`, `0`, `7d`, `3600`, `1m`, `12h`, `365d` accepted in the appropriate fields; `-1`, `1.5h`, `366d`, empty, overflow and cleanup `0`, `59s`, `off` rejected. Remote CLI cannot change them.
3. Set a short test retention/interval on a backed-up dataset; verify expired repeaters disappear immediately on config change, recent repeaters and every non-repeater remain. Verify zero/future timestamps and exact age boundary retained (requires controlled contact fixtures).
4. Check subsequent scheduled scan with display asleep and phone disconnected; set retention off and verify no new automatic deletions. Change interval and check rescheduling.
5. Verify revision-driven UI update, smartphone removal push (or full refresh), normal re-add on fresh advert and contact stream recovery after a revision change.
6. Use UI setters from owner-safe application callbacks; check queue return, operation result, readback, unrelated settings preservation. No UI screen is delivered.
7. Wait for normal SD batch or perform graceful reboot; verify both config fields and deletions persisted. Reboot with a v4 backup separately to confirm migration defaults. Test invalid UTC and shutdown/RF deferral when practical.
8. Regress private/channel messaging, BLE reconnect, GPS, SD loading, battery shutdown and USB shutdown protection. Restore preferred retention and 12-hour interval after testing.

Verification in this delivery: source review and Git blob baseline matching; native compilation and physical verification pending. No version bump or GitHub publication.
