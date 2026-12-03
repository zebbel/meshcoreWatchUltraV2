# WatchUI — owner, settings and application lifecycle

[Documentation home](../README.md) · [Header](../../watch_ui/watch_ui/include/watch_ui.h) · [Source](../../watch_ui/watch_ui/watch_ui.cpp) · [Application guide](ApplicationDevelopment.md)

One unpinned task, priority 4, 16 KiB internal stack. Exclusive LVGL, EEZ and panel owner after Startup. Main retains other hardware operations and forwards changed cached values; no extra hardware polling or EventBus registration. 16-report touch FIFO, overflow cancels/resynchronizes gesture. Existing EEZ object tree is retained during sleep.

```mermaid
flowchart TD
A["Startup"] --> B["Init LVGL and pointer / ui_init / application init"]
B --> W["Blank wake"]
W --> R["Resume / tick / redraw"]
R --> S["Show"]
S --> T["Awake LVGL and application ticks"]
T -->|Inactivity without VBUS| D["Suspend / sleep"]
D -->|Touch / buttons / wrist / VBUS| W
T -->|Shutdown transaction| Q["Quiesce and acknowledge"]
Q -->|Recovery| W
```

Default 10 s timeout, 40% brightness, touch/wrist wake true. POWER short and BOOT reset activity; 2 s POWER wakes for confirmation; wrist wakes asleep only. Touch wake is consumed until active release. A valid normal charger indication (`BatteryState::charger_connected`, VBUS good AND NOT VINDPM) keeps the display awake even fully charged; loss of that indication restarts timeout. Retain the last valid indication on invalid sample. The separate conservative `external_power_possible` flag is for System and shutdown safety, not display wake. Awake app tick roughly every 100 ms; held input processed 33 ms; LVGL schedules its own deadlines. No periodic UI tick asleep and no wake on network activity. Startup 250 ms blank animation window accommodates existing 200 ms fade, followed by full successful redraw. Future longer animations may require review. Fault stays headless; no automatic retry.

## Public API

Namespace `watch_ui`:

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main only; create owner, which waits for Startup. |
| `void loop()` | Main only; compare snapshots and notify UI; never render. |
| `Settings get_settings()` | WatchUI owner only; current desired volatile settings. |
| `esp_err_t set_settings(const Settings &settings)` | WatchUI owner only; validate and apply after callback returns. Wrong task returns ESP_ERR_INVALID_STATE, invalid brightness or zero inactivity ESP_ERR_INVALID_ARG. Hardware commands may be asynchronous. |

### Settings

| Field(s) | Meaning |
| --- | --- |
| `inactivity_ms` | uint32_t default 10000; >0 ms. |
| `brightness_percent` | uint8_t default 40; 0..100. |
| `touch_wake` | bool true; disabled uses touch sleeping during screen sleep. |
| `wrist_wake` | bool true; affects only wrist feature, not steps or others. |

No storage schema or actual screen selection in owner. User hooks (`watch_ui::application::init()` and `tick()` in [WatchApplication.h](../../watch_ui/watch_ui/include/WatchApplication.h)) are owner-only; init once after generated objects exist, tick immediately on wake and every 100 ms while awake. Generated `ui_init()` and `ui_tick()` are called by infrastructure; don't duplicate them. Shutdown hold suspends ticks, sleeps panel and touch, reports transaction; recovery restores prior state as possible. [PowerService](../services/PowerService.md), [LVGL port](LvglPort.md), [legacy design](../WatchUI.md).
