# Shared status overlay

[Manual home](../README.md) · [Section index](README.md)

[Implementation](../../watch_ui/application/StatusOverlay.cpp) · [Generated objects](../../watch_ui/generated/screens.h) · [Application flow](ApplicationFlow.md)

## Design and lifetime

At initialization `status_overlay::init()` creates one unstyled full-display LVGL container on `lv_layer_top()` and reparents every child from the generated `objects.status_overlay` screen to it. `ui_helpers::make_passive()` removes interactive flags so it does not intercept gestures or page controls. The generated overlay host is not an ordinary application destination.

| Generated object | Meaning |
| --- | --- |
| `objects.status_battery_text` | Battery percentage with % suffix, or `--%` if unavailable. |
| `objects.status_battery_icon` | Normal/charging glyph at 10% increments, 95% or above treated as full. Invalid value uses the empty level. |
| `objects.status_bluetooth_icon` | Hidden when disabled; gray while enabled and not connected; original EEZ color while connected/authenticated. |
| `objects.status_gps_icon` | GNSS state as below. |

### GPS icon

| Observation (priority order) | Icon |
| --- | --- |
| Effective mode disabled and receiver not powered | Gray off |
| Live position | Green fix |
| On-demand, waiting, receiver powered and in standby/starting, no stream/view/one-shot | White normal GPS |
| Other enabled/powered conditions without a live fix | Orange searching |

A retained or stale fix is not a live fix. In On-demand mode quiet standby is intentional and does not mean acquisition failed. See [GPSService](../services/GPSService.md).

## Update path

The application forwards battery, charger, link, MeshCore, GPS and overflow events to the overlay before ordinary controller event handling. The overlay reads current cached snapshots, checks visibility and display state, and uses change-detecting setters. The applied waking transition refreshes before the first full-frame render. Updates do not wake the display or reset inactivity. There is no separate timer/task.

Charging hides the overlay and shows its own percentage/arc; exit restores the overlay and normal brightness. All LVGL work is on WatchUI. When changing the EEZ design, retain named objects, glyph/font bindings and passive behavior; update application bindings to match a new export.
