# Shared EEZ status bar

Baseline: `2941d7e0b742718f302eea73b6f460c41c8ae02d` (user's exported status bar and removal of old per-page widgets).

## Design and lifetime

The EEZ `StatusBar` User Widget is instantiated once on `StatusBarHost` (`SCREEN_ID_STATUS_BAR_HOST`). The generated `objects.obj1` wrapper is 410 × 80 and contains the background plus four indicators as siblings. `status_bar::init()` validates this hierarchy after EEZ creation, removes clickable, click-focusable and scrollable flags recursively, then reparents **the wrapper** to `lv_layer_top()` and aligns it to the top center. Do not reparent only `objects.obj1__status_bar`: it is the background, not the indicators' parent. No new LVGL widgets are created. The host remains a generated screen, but has no application controller and is not selected by the application. The overlay appears on all five ordinary registered pages, including Charging, Pairing and Shutdown; future pages also inherit it. Allow 80 pixels at the top in EEZ page designs where needed. It has no interactive controls and must not intercept page touches.

| Current EEZ export object | Purpose |
| --- | --- |
| `objects.obj1` | Whole user-widget wrapper, moved to top layer |
| `objects.obj1__status_bar` | Background |
| `objects.obj1__status_battery_text` | Percentage label, `--%` if unavailable |
| `objects.obj1__status_battery_level` | Battery bar, zero if percentage unavailable |
| `objects.obj1__status_charging_icon` | Visible only with a valid actual-charging observation |
| `objects.obj1__status_bluetooth_icon` | Hidden when disabled; gray when enabled/disconnected; original EEZ color when connected |

The original connected color is captured before any runtime color update. Widget setters avoid unnecessary invalidation by comparing the current value/flag/color. The original charging page's large percentage label and arc remain screen-specific; the Info clock and Pairing PIN remain screen-specific too. No GPS indicator exists in this export, so none is added. If re-exporting EEZ changes the anonymous `obj1` identifier or the hierarchy, update the exact bindings in `StatusBar.cpp` and `UiBindings.cpp`. Consider giving the user-widget instance a stable name in EEZ in a future designer update. Do not edit generated C/H sources to add application behavior.

## Central update path

`Application.cpp` initializes the overlay once before policy initialization. Its global `on_event()` forwards events to `status_bar::on_event()` before passing them to the unchanged display policy; it retains the policy's consumed result. Existing global subscriptions cover `BatteryStatusChanged`, `ChargerConnected`, `ChargerDisconnected`, `BluetoothLinkChanged`, `MeshCoreStateChanged` and `Overflow`. The bar uses current cached battery and Bluetooth snapshots. No new subscriptions are necessary, and Info/Main no longer subscribe solely to update a status widget. Info keeps its clock timer and reconciliation on Overflow/MeshCoreStateChanged.

`DisplayPolicy.cpp` calls `status_bar::refresh()` on the existing `waking` display transition, before the framework's blank full-frame render. Refresh is skipped while asleep, sleeping-pending, faulted, shutdown-held or not requested awake. The application does not wake the display, reset inactivity timers, call panel I/O or add any periodic timers/tasks for the bar. All LVGL operations run on the WatchUI owner. LVGL invalidation and existing framework refresh scheduling render changes; no separate LVGL handler/flush is invoked. The shared widget remains owned by the display's top layer for its lifetime, independent of screen selection.

## Native acceptance (pending)

1. Reconfigure/build/flash with the current EEZ export, check normal startup and no StatusBar hierarchy error.
2. Battery-only boot stays dark; touch/wrist/BOOT wake shows the correct live battery and Bluetooth values on the first frame.
3. Info ↔ Main navigation shows exactly one bar at a fixed top position; all gestures including a touch within the bar area reach the page normally.
4. Check percentage changes, invalid percentage handling if observable, charging lightning, and BT off/enabled/disconnected/connected states.
5. Charging page retains its large percentage and arc; charger connection/removal and temporary Info/Main detours work.
6. Pairing PIN and Shutdown controls remain usable; cancel and USB shutdown veto work. Confirm battery-only shutdown and reboot.
7. Verify display sleep/wake, timeouts, brightness and persistent SD settings remain unchanged; battery/link events do not wake a sleeping display merely to refresh the bar.
8. Check ordinary MeshCore messaging and reconnect.

No native build, physical acceptance, host tests, generated EEZ modifications, version increment or GitHub publication were performed by the developer in this update. The layout and touch behavior require real watch verification.
