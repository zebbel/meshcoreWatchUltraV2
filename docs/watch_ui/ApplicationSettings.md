# Persistent WatchUI application settings

Baseline: `07cb6f18e0b0aafb86101dea194cb8e1dd105c4e` (watch_ui application cleanup). This update adds application-only persistent preferences. There is no settings screen, host-side test or new firmware version. Native build and physical watch acceptance are pending.

## File layout and defaults

`/sdcard/application/settings.ini` is a text file on the same managed SD card used by MeshCore. The application does not modify MeshCore contacts, channels, identity, node configuration, Bluetooth bonds, NVS, SD driver policy or generated EEZ files. The default configuration is:

```ini
# MeshCore Watch application settings

[display]
info_timeout_ms=5000
main_timeout_ms=10000
brightness_percent=40
charging_brightness_percent=20

[input]
touch_wake=true
wrist_wake=true
double_tap_ms=300

[shutdown]
confirmation_timeout_ms=30000
```

| C++ member | File key | Range |
|---|---|---|
| `inactivity_ms` | `display.info_timeout_ms` | 1–4294967295 ms |
| `main_timeout_ms` | `display.main_timeout_ms` | 1–4294967295 ms |
| `brightness_percent` | `display.brightness_percent` | 0–100 |
| `touch_wake` | `input.touch_wake` | true/false |
| `wrist_wake` | `input.wrist_wake` | true/false |
| `charging_brightness_percent` | `display.charging_brightness_percent` | 0–100 |
| `double_tap_ms` | `input.double_tap_ms` | 1–4294967295 ms |
| `shutdown_confirmation_timeout_ms` | `shutdown.confirmation_timeout_ms` | 1–4294967295 ms |

All durations are integer milliseconds. Zero intervals are invalid. Brightness zero is permitted by the existing display API. The confirmation timeout changes only the duration of the ordinary confirmation prompt; physical key timing, shutdown authorization, battery-only checks, USB protection, shutdown drain/recovery deadlines and PMU safety are not configurable here.

The parser accepts LF/CRLF, a UTF-8 BOM, surrounding spaces/tabs, blank lines, full-line `#` or `;` comments, and `true`/`false` or `1`/`0` for booleans. Section/key names are case-sensitive. Values of known integer fields must be unsigned decimal with no suffix, sign, inline comment or extra text. Unknown well-formed section/key pairs are ignored; missing known keys retain their defaults. Duplicate known keys, malformed lines, embedded NUL/control characters, out-of-range values and read errors reject the entire configuration. Maximum file size is 8192 bytes and maximum line length is 192 bytes (excluding LF, including CR if present). A file containing no known fields is valid and supplies defaults. An explicit save writes only current schema keys, so unknown keys and user comments are not retained; keep a copy before downgrading firmware or editing the file externally.

## API and ownership

All calls belong to the WatchUI owner after framework initialization; no ISR or cross-task access. The original `get_settings()` and `set_settings()` remain source-compatible. New fields are appended, not inserted among existing fields.

```cpp
Settings get_settings();
esp_err_t set_settings(const Settings &settings);
esp_err_t load_settings();
esp_err_t save_settings();
esp_err_t reset_settings();
bool settings_dirty();
```

- `get_settings()` returns the accepted preferences in RAM, not instantaneous hardware state. Hardware display requests are deferred by the framework. Direct framework calls do not change the stored preferences.
- `set_settings()` validates the full schema before requesting framework changes. It never writes to the card. The existing partial-acceptance contract is retained: if a later framework request fails, earlier accepted fields remain effective. Use `get_settings()` after an error, and don't save automatically on failed apply. Charging brightness is used while the charging page is selected; leaving Charging restores normal brightness. Timeout changes take effect at the next timer start; an already running timer retains its configured interval. Changing double tap updates the framework's gesture configuration immediately. Settings application is owned by WatchSettings.cpp; brightness uses the latest requested navigation target.
- `load_settings()` reads a complete candidate, releases the SD session and consumer, then applies the candidate. Missing/corrupt/unreadable files do not change RAM; the startup caller explicitly applies defaults on failure. If valid data was read but framework application fails, earlier accepted requests may remain effective under the same setter contract. Reload discards unsaved RAM preferences on success; a future settings screen should confirm that action.
- `save_settings()` validates the current accepted RAM preferences and writes them only when explicitly called. It writes even if the snapshot is unchanged (for example to save to a newly inserted card). Check `settings_dirty()` to skip unnecessary calls. Success includes SD release. A failed operation does not clear dirty state; if replacement already succeeded but release failed, the new file may exist despite the error. A retry or reload can confirm it.
- `reset_settings()` applies `Settings{}` in RAM. It does not erase, rewrite or create any file. Call `save_settings()` explicitly if defaults should survive reboot.
- `settings_dirty()` compares the complete schema against the last confirmed primary snapshot. It is true when no primary was loaded/saved, when loaded from backup, or after a failed I/O operation. It is not a continuous card-presence or external-edit check. A successful load of an older file with missing fields is clean because defaults supply those fields.

All APIs returning an error reject a wrong task through `ESP_ERR_INVALID_STATE`. SD operations also reject active shutdown phases. `ESP_ERR_NOT_FOUND` means missing card or no primary/backup file; `ESP_ERR_INVALID_RESPONSE` indicates malformed known settings or readback mismatch; `ESP_ERR_INVALID_SIZE` indicates a parser size limit; `ESP_ERR_INVALID_ARG` means invalid RAM values; other errors can originate from SD, filesystem or framework requests. Getters remain owner-only, without cross-task synchronization.

## Explicit write and recovery

1. Request the existing SD driver as consumer `watch-settings`.
2. Open `hardware::sd::Session`; check success before any standard VFS access.
3. Create `/sdcard/application` if needed (only during explicit save). Write `settings.tmp`, flush, `fsync`, close and read it back through the same parser. Reject the replacement if any check fails.
4. If `settings.ini` exists, remove the previous `settings.bak` and rename the current primary to `settings.bak`. Rename the verified temporary file to `settings.ini`. On failed final rename, attempt to restore the previous primary. When primary was absent, retain any existing backup. The previous primary is kept as backup after a successful replacement.
5. Close every handle, release the exclusive session, then release the SD request. If another consumer remains, the SD driver retains power only under that consumer's ownership. If last-release cleanup fails and the request is still retained, schedule a one-shot retry (global timer ID 1) until released. This retries cleanup only, never loading/saving data; it is inactive in normal operation. If timer registration fails, the error is logged and a later explicit operation retries release. The SD driver's terminal fault/reboot policy is unchanged.

Startup prefers `settings.ini`. If it is absent, a valid `settings.bak` is used (e.g. power loss between renames); explicit save reconstructs the primary. A malformed/unreadable primary is not silently replaced or bypassed. A leftover `settings.tmp` is never trusted on load. If both primary and backup are absent or a selected configuration cannot be read, use defaults at startup. No automatic creation, repair, save on shutdown, or SD writes while adjusting settings. Explicit save may replace malformed settings after the user has chosen to save. Keep independent backups: FAT metadata and unexpected card/power failures are not guaranteed atomic by this procedure.

I/O is synchronous on the existing UI owner. Use it at startup or a deliberate Save/Reload action, not in frame rendering, activity observation, or slider callbacks. Card mounting and shared SPI lock contention can delay UI responsiveness; the underlying SD API has its own timeouts. No new task, permanent SD request or normal periodic wake is introduced. If a future settings screen needs nonblocking saves, that requires a separately agreed owner-safe asynchronous design.

## Add another preference

Edit `watch_ui/application/include/WatchSettingsFields.inc`. Append a definition, keeping existing keys and member order stable:

```cpp
WATCH_SETTING(uint32_t, example_timeout_ms, "display", "example_timeout_ms", 2000, 1, UINT32_MAX)
```

The structure's default member, validation, reader, writer and dirty comparison are generated from that same entry. For application-only fields, successful `set_settings()` copies the whole accepted schema, so no additional persistence logic is needed. Use the member in application policy or screen code. If a preference requires a framework operation, add that operation and its accepted-state handling to the private `apply_settings()` in `WatchSettings.cpp` before the complete assignment. The codec currently supports bool and unsigned numeric members up to 32 bits; other types need an explicit codec extension. Keep defaults and bounds representable in their type and preserve the bounded file/line format. No schema version or binary struct migration is necessary for additive numeric/boolean settings.

## Native and physical acceptance checklist (pending)

- Build ESP-IDF and flash without erasing SD/NVS; verify correct existing identity, contacts, channels and normal boot behavior.
- With no application settings file, check defaults and that boot creates no settings directory/file. With SD removed, verify UI still starts with defaults (existing MeshCore SD limitations remain).
- Create `application/settings.ini` on the card with distinct valid values while the watch is powered off. Reinsert and boot; verify both brightness values, Info/Main timeouts, touch/wrist wake, double-tap and shutdown prompt timing.
- Try a partial file and unknown keys; verify defaults fill missing fields. Try invalid brightness, zero timeout, duplicate known key, malformed line and oversized file; verify defaults at boot and unchanged original file. Restore a valid file.
- From an owner-side application callback, change a setting using `set_settings()`. Verify immediate hardware/input requests and timeout changes at the next timer start, `settings_dirty()`, unchanged file, and loss of unsaved changes on reboot. Call `save_settings()` explicitly and verify all keys are written, dirty clears, and settings survive reboot. Save twice and check backup contains the prior file. Remove the primary with watch powered off and verify backup recovery; explicitly save to restore the primary.
- Call `reset_settings()` without saving, then reboot to confirm previous saved settings remain. Reset and save explicitly to persist defaults.
- Check save failure with unavailable SD, no loss of current RAM settings, and normal SD release/rail shutdown after successful operations. Verify normal radio, BLE, display sleep/wake, charging, battery shutdown and USB shutdown veto. Do not remove SD during an active write as a routine test.

No new automated host tests were created or run. Actual SD timing, boot latency and power consumption remain unmeasured until target testing.
