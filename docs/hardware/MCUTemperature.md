# MCU temperature — ESP32-S3 internal sensor

[Manual home](../README.md) · [Section index](README.md)

[Task ownership](../TASKS.md) · [Source component](../../hardware/MCUTemperature/) · [Public header](../../hardware/MCUTemperature/include/MCUTemperature.h)

Provides an on-demand internal MCU temperature conversion for the current single consumer (MeshCore through the Services platform bridge).

**Namespace:** `hardware::mcu_temperature` · **Include:** `#include "MCUTemperature.h"`

## Hardware and ownership

| Property | Value |
| --- | --- |
| Owner | Single task-context consumer; currently MeshCore |
| Hardware | ESP32-S3 internal temperature sensor |
| Task | None; no continuously enabled sensor |

## Dependencies and control flow

```mermaid
flowchart TD
M["MeshCore telemetry"] --> B["Services platform callback"]
B --> T["MCU temperature driver"]
T --> S["Internal sensor conversion"]
```

## Public API

| Signature | Contract / calling context |
| --- | --- |
| `esp_err_t read_celsius(float &out)` | Single consumer, synchronous on-demand Celsius reading. No concurrent calls or ISR. Check result before using output. |

## Public types and constants

No public driver-specific enums, structures or constants. The output is a `float` in degrees Celsius.
## Operation, errors and power behavior

This is chip temperature, not ambient or skin temperature. Configured sensor range 10–80 °C; nonfinite results rejected and output only assigned on successful conversion and cleanup. Install/enable/read/disable/uninstall per request. Cleanup failure latches fault and retains SDK handle; no repeated allocation. No continuous sampling or extra worker. Existing telemetry path decides when authorized readings are requested. Application code should not compete with MeshCore for the sensor.

## Usage

Use existing MeshCore telemetry; do not independently call this driver from an EEZ tick.
