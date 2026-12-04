# EEZ Studio integration

[WatchUI](WatchUI.md) · [Application guide](ApplicationDevelopment.md) · [Designer](../../watch_ui/designer/) · [Generated source](../../watch_ui/generated/)

Designer and firmware LVGL versions must both be 9.5.0; Flow disabled. User owns `watch_ui/designer/WatchUI.eez-project`, exports under `watch_ui/generated/`, and application logic in [`watch_ui/application/`](../../watch_ui/application/) (Stage 8.1). The application source list is [`application/sources.cmake`](../../watch_ui/application/sources.cmake), included by the existing WatchUI component; the old `WatchApplication.cpp` is not compiled. The component compiles generated C sources explicitly; if export adds/removes files, update [CMakeLists.txt](../../watch_ui/watch_ui/CMakeLists.txt) accordingly. Never edit generated files to implement durable application behavior: regeneration replaces them. Keep custom logic in user-owned hooks/actions outside generated code where compatible with EEZ declarations.

```mermaid
flowchart TD
D["EEZ Studio project"] --> G["Generate C screens / assets / ui functions"]
G --> C["WatchUI component build"]
A["application/Application.cpp / DisplayPolicy.cpp"] --> C
C --> O["WatchUI task"]
O --> L["LVGL 9.5.0"]
```

## Build and ownership

Existing export requires Montserrat 20, 28, 30; `sdkconfig.defaults` does not override an existing sdkconfig. Enable `CONFIG_LV_FONT_MONTSERRAT_20`, `_28`, `_30` in the actual config via `idf.py menuconfig` if needed. Preserve the existing EEZ custom clock font, build dependencies and exports. Generated `ui_init()` creates screens and selects Main; `ui_tick()` runs current screen tick, `loadScreen(enum ScreensEnum)` selects generated screens on UI owner only. Existing Main, Charging, Pairing designs may contain placeholder labels; do not treat designer values as real battery/time/passkey. User must implement data binding and actions. Actual objects and names come from [screens.h](../../watch_ui/generated/screens.h); no assumptions about future export names.

Use owner-only calls from `application::init/tick/on_event`, temporary policy hooks or LVGL callbacks. Display commands use the [deferred public API](WatchUI.md). Global [event delivery](Events.md) is available in 8.2. The timer/screen lifecycle and input arbitration integration remains in later approved increments in the [Stage 8 specification](../WATCH_UI_STAGE8.md). Do not initialize LVGL twice, call `ui_tick()` from Main, implement blocking waits in callbacks, manipulate touch/panel power independently, or put pairing secrets in logs. See [ApplicationDevelopment](ApplicationDevelopment.md).
