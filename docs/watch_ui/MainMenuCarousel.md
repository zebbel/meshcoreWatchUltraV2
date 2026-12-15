# Main menu carousel

Baseline: `f0c5c05f185f042b438338e41c340635c41bb8ae` (main).

MainScreen owns behavior; EEZ owns artwork and the widget tree. No generated
files are modified. This is a replacement for the original empty MainScreen,
not an incremental patch on the earlier mirror-widget proposal.

## Circular scrolling

Based on LVGL's official `examples/scroll/lv_example_scroll_circular.c`:
move existing boundary children using `lv_obj_move_to_index`, update layout,
and compensate their displacement with `lv_obj_scroll_to_x(..., LV_ANIM_OFF)`.
No cloned objects or new timers. LVGL 9.5 public APIs only. The four original
slots are retained, including their original button pointers and styles.

The 360 px viewport, 120 px equal slots, 10 px gap, and symmetric 120 px padding
provide two interior snap positions. Start with GPS / Messages / Contacts /
Activity, centered on Messages. When dragging past the interior centers,
recycle the opposite offscreen boundary slot, measuring a surviving anchor
before/after layout. This preserves the visible positions. A recursion guard
covers the scroll events emitted by the compensation. Scroll-one, center snap,
and momentum remain native LVGL behavior. Reordering is deferred during native
snap animations; the scroll-end handler checks the actual position against the
animation endpoint before recycling a centered boundary slot. On exit/sleep,
stop any pending snap animation and settle to the nearest item. Enter/wake
preserve that item. Scaling is applied to buttons, not the fixed layout slots;
100% at the center, down to 50% at half the viewport width.

## Selection

`LV_EVENT_CLICKED` logs `MainScreen: Menu selected: Messages` (or Contacts,
Activity, GPS) using the original button identity, independent of child index.
No navigation yet. Clicks are gated by normal display/visible-screen state.

## Target verification

Native ESP-IDF build and physical watch checks are required. No host tests.
- Boot: Messages centered, GPS left, Contacts right.
- Swipe repeatedly in both directions: four-item circular order, no blank end.
- Slow, fast, reversed and consecutive swipes; verify snap and scaling.
- Tap each item: exactly one matching log; a swipe must not log a selection.
- Leave Main during a snap; reenter and verify nearest item is retained.
- Sleep/wake, charging and pairing transitions, normal inactivity behavior.
- Check rendering latency and heap with LVGL transform layers active.

Four equal fixed-width items are assumed; extend the item table and review the
geometry/recycling band if the EEZ menu changes. No runtime duplicate widgets,
but LVGL scaling can allocate temporary render layers. Native behavior has not
been tested on the watch.
