# EEZ Studio integration

[WatchUI](WatchUI.md) · [Application guide](ApplicationDevelopment.md) · [Designer](../../watch_ui/designer/) · [Generated source](../../watch_ui/generated/)

Designer and firmware LVGL versions must both be 9.5.0; Flow disabled. User owns `watch_ui/designer/WatchUI.eez-project`, exports under `watch_ui/generated/`, and application logic in [`watch_ui/application/`](../../watch_ui/application/) (Stage 8.1). The application source list is [`application/sources.cmake`](../../watch_ui/application/sources.cmake), included by the existing WatchUI component; the old comment-only `WatchApplication.cpp` is not compiled and is removed by Stage 8.7 cleanup. The component compiles generated C sources explicitly; if export adds/removes files, update [CMakeLists.txt](../../watch_ui/watch_ui/CMakeLists.txt) accordingly. Never edit generated files to implement durable application behavior: regeneration replaces them. Keep custom logic in user-owned hooks/actions outside generated code where compatible with EEZ declarations.

```mermaid
flowchart TD
D["EEZ Studio project"] --> G["Generate C screens / assets / ui functions"]
G --> C["WatchUI component build"]
A["application/Application.cpp / DisplayPolicy.cpp"] --> C
C --> O["WatchUI task"]
O --> L["LVGL 9.5.0"]
```

## Build and ownership

Existing export requires Montserrat 20, 28, 30; `sdkconfig.defaults` does not override an existing sdkconfig. Enable `CONFIG_LV_FONT_MONTSERRAT_20`, `_28`, `_30` in the actual config via `idf.py menuconfig` if needed. Preserve the existing EEZ custom clock font, build dependencies and exports. Generated `ui_init()` creates screens and selects Main; `ui_tick()` runs current screen tick, `loadScreen(enum ScreensEnum)` now enters the deferred navigation gateway on the UI owner; the original generated implementation retains its bookkeeping and fade. Existing Main, Charging, Pairing designs may contain placeholder labels; do not treat designer values as real battery/time/passkey. User must implement data binding and actions. Actual objects and names come from [screens.h](../../watch_ui/generated/screens.h); no assumptions about future export names.

Use owner-only calls from `application::init/on_timer/on_event`, optional input/transition observers or LVGL callbacks. Display commands use the [deferred public API](WatchUI.md). Global [event delivery](Events.md) is available in 8.2. [Screen lifecycle and navigation](Screens.md) are implemented in 8.4; input arbitration is implemented in Stage 8.5 in the [Stage 8 specification](../WATCH_UI_STAGE8.md). Do not initialize LVGL twice, call `ui_tick()` from Main, implement blocking waits in callbacks, manipulate touch/panel power independently, or put pairing secrets in logs. See [ApplicationDevelopment](ApplicationDevelopment.md).

## Stage 8.3 generated refresh

No fixed 100 ms `ui_tick()` cadence remains. Blank wake refreshes before full-frame show; delivered events, timer callbacks and relevant input work trigger generated refresh before rendering. Ordinary LVGL deadlines alone do not trigger it. Request an explicit coalesced refresh with `watch_ui::eez::request_refresh()` on the owner; requests asleep wait until wake. The generated screen dispatcher and LVGL timers/animations are unchanged; navigation requests and transition completion also request binding refresh. Current screen ticks are empty. If a later export needs periodic evaluation, start a repeating eligible application timer; see [Timers](Timers.md).

## Stage 8.4 build gateway

Only `generated/ui.c` receives `loadScreen=watch_ui_generated_loadScreen` as a source-specific compile definition. All other translation units call the normal C gateway symbol, including EEZ-native actions. The original implementation still updates its private index and invokes the fade. `ui_init()` calls its original loader within the generated TU; the framework discovers the initial target after init. See [Screens](Screens.md) for supported paths, deferred asleep selection, completion and re-export constraints. Do not call raw LVGL screen-load functions or the renamed symbol from user code. The stub build verifies the define is scoped to one C source; native ESP-IDF linking remains unverified.
