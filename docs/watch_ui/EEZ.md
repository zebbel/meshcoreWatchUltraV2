# EEZ Studio integration

[Manual home](../README.md) · [Section index](README.md)

[Designer project](../../watch_ui/designer/WatchUI.eez-project) · [Generated C/H](../../watch_ui/generated/) · [Component build](../../watch_ui/watch_ui/CMakeLists.txt)

Designer and firmware LVGL versions must both be **9.5.0**; Flow disabled. The user owns the EEZ project, generated export and application code. Keep durable behavior in `watch_ui/application/`, not generated source. Add application sources explicitly to [sources.cmake](../../watch_ui/application/sources.cmake). Immediate generated `*.c` files are discovered at CMake configure time, nonrecursively. Remove stale export files only after checking the designer references; run `idf.py reconfigure` after adding/removing generated C files, then `idf.py build`.

## Fonts and assets

The saved SDK configuration enables Montserrat 20/28/30 (`CONFIG_LV_FONT_MONTSERRAT_20`, `_28`, `_30`). Custom exported fonts are battery_40, bluetooth_40, clock_96, gps_40 and menu_110, as listed in [fonts.h](../../watch_ui/generated/fonts.h). Keep the required glyph ranges, notably digits and punctuation for clock, measurement and percentage labels. For icon fonts retain the codepoints used by the generated `Icons*.h` bindings. Verify the actual widget/font references in EEZ before deleting any asset. Preserve matching C and header exports; re-export and build rather than hand-editing generated glyph tables.

## Global Back widget

Keep a single button named `status_back_button` as a direct child of the generated `status_overlay` screen. The firmware reparents it to the LVGL top layer during initialization. Enable Clickable, disable Scrollable, and leave the button’s EEZ navigation/event actions empty. Keep the battery, BLE and GPS indicators unchanged and reserve the Back touch area on other pages. After regenerating, check that `objects.status_back_button` exists in `screens.h`. Screen-specific Back destinations belong in the C++ `on_back()` handlers. See [Status overlay](StatusBar.md).

## Screen binding and refresh

`ui_init()` creates generated objects; the framework discovers the initial selection, and application registration/policy selects the desired page. Consult [screens.h](../../watch_ui/generated/screens.h) for exact generated names. Native EEZ `loadScreen()` enters the deferred navigation gateway just like `navigation::show()`. Only generated `ui.c` receives the compile definition `loadScreen=watch_ui_generated_loadScreen`, preserving internal generated bookkeeping and fades; other units call the gateway. Do not call raw LVGL screen-load functions or the renamed loader from application code. See [Screens](Screens.md).

Blank wake refreshes before full-frame show. Delivered events, application timers, input and navigation work trigger generated refresh; ordinary LVGL deadlines alone do not. Owner-only `watch_ui::eez::request_refresh()` coalesces an explicit request; asleep requests wait for wake. There is no fixed mandatory `ui_tick()` cadence. Use a display-eligible screen timer if a future binding requires periodic updates.

Use [Application development](ApplicationDevelopment.md) for data binding, actions, timers and thread ownership. Do not initialize LVGL twice, render from Main, block LVGL callbacks, directly change panel/touch power or log pairing secrets.
