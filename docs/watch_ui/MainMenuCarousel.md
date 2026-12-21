# Main menu carousel

[Manual home](../README.md) · [Section index](README.md) · [MainScreen.cpp](../../watch_ui/application/screens/MainScreen.cpp)

MainScreen owns behavior; EEZ owns artwork, the widget tree and the cyclic menu order. It supports five or more equal-width slots with named buttons under `objects.menu_carousel`, including even item counts. The item table in MainScreen.cpp maps the generated buttons to destinations and supplies the expected slot count; the table order does not determine the visual order. The current EEZ order is Settings, GPS, Sleep, Messages, Contacts, Activity. The first EEZ child (currently Settings) is centered at initialization. GPS and Sleep navigate to application screens; Settings opens the generated Settings page, which does not yet have a registered settings controller. Messages, Contacts and Activity are placeholders.

## Drag, snap and wrap

The controller manages the LVGL scroll offset itself, disabling native scrolling, momentum, elastic behavior and snapping. It validates viewport/slot geometry (even difference, width at least one slot and no more than three slots plus two gaps), uses 10 px gap, symmetric padding, pitch equal to slot width plus gap, and the selected slot at index `item_count / 2` (integer division). At least two neighbors on either side keep a one-slot drag and subsequent rotation within the available slot geometry.

Raw touch tracking captures movement after 8 px slop and cancels native pointer clicks when captured. Initial vertical movement can become a horizontal drag if later displacement is predominantly horizontal; a swipe of at least 30 px may also have up to 8 px greater vertical displacement. Once horizontal, the drag remains locked to that axis and is bounded to one pitch either direction. Release snaps to a neighbor once horizontal displacement reaches 30 px, otherwise centers the selected card. The 130 ms ease-out snap animates the existing scroll offset; allocation failure centers directly. Scale is 256 (100%) at center, 141 at one pitch, minimum 102. Scaling affects buttons, not layout slots. Each scale is calculated from the measured center scroll anchor, actual scroll offset, current slot index and fixed pitch, avoiding per-frame widget-coordinate queries; unchanged scales are not applied again.

Once snap finishes, rotate the existing boundary children using `lv_obj_move_to_index` to normalize the selected card into the middle, measuring an anchor to compensate layout offset. No reordering while dragging. A new press can interrupt snap, rebase to the nearest card while preserving position, and consume that contact so a moving card cannot accidentally activate. Sleep, exit, cancellation or lost pointer-held reconciliation settles to the nearest card. Enter/wake preserve the nearest selection.

## Selection and validation

Ordinary taps use LVGL button clicks. Accept them only when Main is awake, selected, fully visible, not transitioning or shutdown-held, and no tracking/snap is active. The button identity maps to its destination; child indices are not action IDs. There is no duplicate widget tree, timer or extra task.

After modifying EEZ, ensure each slot and its named button appear once in the MainScreen item table, with all slots equal in width. No separate item-count constant needs editing. Reordering the EEZ children changes the cyclic order and the first selection after reboot. Test startup selection, wrapping both directions, short/diagonal swipes, slow/reversed drags, consecutive interrupted snaps, vertical drags without unwanted page activation, independent ordinary taps, Settings/GPS/Sleep destinations and wake/charging/pairing transitions. See [Application flow](ApplicationFlow.md).
