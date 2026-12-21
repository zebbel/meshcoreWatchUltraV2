# Shared status overlay

[Manual home](../README.md) · [Section index](README.md)

[Implementation](../../watch_ui/application/StatusOverlay.cpp) · [Generated objects](../../watch_ui/generated/screens.h) · [Application flow](ApplicationFlow.md)

## Design and lifetime

At initialization `status_overlay::init()` reparents the generated Back button directly to `lv_layer_top()`, then creates one unstyled full-display container above it for the remaining overlay children. `ui_helpers::make_passive()` removes the interactive flags from both trees; only the Back button is made clickable again. The indicators remain touch-transparent and the generated overlay host is not an ordinary application destination.

| Generated object | Meaning |
| --- | --- |
| `objects.status_battery_text` | Battery percentage with % suffix, or `--%` if unavailable. |
| `objects.status_battery_icon` | Normal/charging glyph at 10% increments, 95% or above treated as full. Invalid value uses the empty level. |
| `objects.status_bluetooth_icon` | Hidden when disabled; gray while enabled and not connected; original EEZ color while connected/authenticated. |
| `objects.status_gps_icon` | GNSS state as below. |
| `objects.status_back_button` | Shared Back button. The owner-side click callback calls `navigation::back()`. |

### Back button

Design the button as a direct, named child of the EEZ StatusOverlay screen with Clickable enabled and Scrollable disabled. Do not assign an EEZ navigation action. Keep its touch region clear of page controls and scrollable lists; the bottom-centered 250 × 48 px region with Y offset −5 leaves a 53 px bottom margin on the 410 × 502 display. Remove page-specific copies of the shared button. The active screen chooses the destination in its own `on_back()` override (see [Screens](Screens.md)). Info and Pairing reject Back; this does not hide the button.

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

Charging hides the indicator container via `set_indicators_visible(false)` and shows its own percentage/arc; the Back button stays on the top layer. Exit restores the indicators and normal brightness. All LVGL work is on WatchUI. When changing the EEZ design, retain named objects, glyph/font bindings and passive behavior; update application bindings to match a new export.
