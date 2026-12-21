# PowerLockDiagnostics

[Manual home](../README.md) · [Section index](README.md)

[Public header](../../core/PowerLockDiagnostics/include/PowerLockDiagnostics.h) · [Implementation](../../core/PowerLockDiagnostics/PowerLockDiagnostics.cpp) · [Sleep diagnostics](../services/SleepDiagnosticsService.md)

Namespace `power_lock_diagnostics`. Accounts for exactly the firmware-owned PM locks below. Wrappers forward SDK acquire/release results; they do not change lock policy. The owners serialize handle use. Stable IDs survive driver teardown/recreation.

| ID / name | Lock type | Owner / reason |
| --- | --- | --- |
| `usb_vbus` | `ESP_PM_NO_LIGHT_SLEEP` | System: unknown or possible external power |
| `gps_uart` | `ESP_PM_NO_LIGHT_SLEEP` | GNSS driver: active UART streaming |
| `sd_active` (`sd-active`) | `ESP_PM_NO_LIGHT_SLEEP` | SD driver: active SD ownership |
| `lvgl_render` | `ESP_PM_CPU_FREQ_MAX` | LvglPort: rendering and DMA drain |

| API | Contract |
| --- | --- |
| `acquire(handle, Id)` / `release(handle, Id)` | Task-context wrappers around actual SDK operations. |
| `begin_window()` / `end_window()` | Single coordinating owner: start/end measurement window; return monotonic boundary time. |
| `reset()` | Clear timing/acquisition totals while preserving current references and active window. |
| `get_snapshot()` | Task-safe copied snapshot, no hardware I/O. |

Each `LockTiming` has name, type, current reference count (`active`), `held_us` and `acquisitions`. Reference counts are maintained even outside measurement windows. Held time is the union of intervals with at least one active reference, clipped to measuring windows. Acquisitions count 0→1 transitions during those windows. The aggregate `no_light_sleep_held_us` is the union across the three no-light-sleep locks, not their sum. `sampled_at_us` is the monotonic sample timestamp during measurement; do not treat CPU-frequency lock time as a no-light-sleep total.

The SleepDiagnosticsService coordinates the windows. This is not a list of SDK locks or an exhaustive explanation of CPU wakefulness: SDK locks, runnable tasks and scheduling can independently prevent sleep. No SDK lock inventory or profiling is needed to interpret these project counters.
