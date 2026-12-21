# Main menu carousel

[Manual home](../README.md) · [Section index](README.md) · [MainScreen.cpp](../../watch_ui/application/screens/MainScreen.cpp)

MainScreen owns behavior; EEZ owns artwork and the widget tree. It requires five equal-width existing slots with named buttons under `objects.menu_carousel`. The item order is Messages, Contacts, Activity, GPS, Sleep. Initial selection is Messages. GPS and Sleep navigate; the other three are placeholders.

## Drag, snap and wrap

The controller manages the LVGL scroll offset itself, disabling native scrolling, momentum, elastic behavior and snapping. It validates viewport/slot geometry (even difference, width at least one slot and no more than three slots plus two gaps), uses 10 px gap, symmetric padding, pitch equal to slot width plus gap, and selected slot at middle index 2.

Raw touch tracking captures movement after 8 px slop, distinguishes horizontal/vertical by dominant axis, and cancels native pointer clicks when captured. Horizontal drag is bounded to one pitch either direction. Release snaps to a neighbor once displacement reaches max(8 px, pitch / 4), otherwise centers the selected card. The 130 ms ease-out snap animates the existing scroll offset; allocation failure centers directly. Scale is 256 (100%) at center, 141 at one pitch, minimum 102. Scaling affects buttons, not layout slots.

Once snap finishes, rotate the existing boundary children using `lv_obj_move_to_index` to normalize the selected card into the middle, measuring an anchor to compensate layout offset. No reordering while dragging. A new press can interrupt snap, rebase to the nearest card while preserving position, and consume that contact so a moving card cannot accidentally activate. Sleep, exit, cancellation or lost pointer-held reconciliation settles to the nearest card. Enter/wake preserve the nearest selection.

## Selection and validation

Ordinary taps use LVGL button clicks. Accept them only when Main is awake, selected, fully visible, not transitioning or shutdown-held, and no tracking/snap is active. The button identity maps to its destination; child indices are not action IDs. There is no duplicate widget tree, timer or extra task.

After modifying EEZ, verify five slots, actual button names and equal widths. Test continuous wrapping both directions, slow/reversed drags, consecutive interrupted snaps, independent ordinary taps, GPS/Sleep destinations and wake/charging/pairing transitions. See [Application flow](ApplicationFlow.md).
