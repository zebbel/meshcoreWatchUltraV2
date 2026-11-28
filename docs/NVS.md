# NVS — milestone 3.2

The adapter wraps ESP-IDF NVS (non-volatile key/value storage) using `hardware::nvs`. Based on the original project's Storage interface, with component-local initialization failure handling. The existing default `nvs` partition is used; no partition or sdkconfig changes. No settings are created by this component.

## API

- `init()` initializes the default partition; failure is fatal (`ESP_ERROR_CHECK`). No automatic erase, including on exhausted pages or unsupported format.
- `init_partition()` initializes a named existing partition and returns its error; `open_partition()` opens a namespace there. `open()` uses the default partition.
- `open()` and `open_partition()` accept `Access::read_only` or `Access::read_write` and a zero-initialized `Handle`. Opening into an already live handle returns `ESP_ERR_INVALID_STATE`.
- `read_blob()` and `read_string()` support a null output pointer to query required length; length is in bytes, including the terminating null for strings. Callers provide adequate buffer space.
- `write_blob()`, `write_string()` and `erase()` return native ESP-IDF errors. `commit()` must succeed before persistence is considered successful. `close()` releases the handle and resets it to zero. Closing is not a substitute for committing.
- `is_not_found()` distinguishes `ESP_ERR_NVS_NOT_FOUND` from other errors. Missing keys are handled by the consumer, not by the adapter.

Each handle has one owner; do not copy it or concurrently use/close it from different tasks. Use separate handles for independent owners and synchronize multi-operation updates where needed. Namespace and key names are at most 15 characters. No application defaults or serialization policy in this component. Use explicit data formats for persistent blobs.

## Power and runtime

No additional task, polling, deadline, EventBus event, wake source or permanent PM lock. ESP-IDF owns flash operations; only access storage from task context and avoid blocking callbacks. Write only when necessary. Existing automatic light sleep configuration is preserved.

## Verification

Expected connected boot: `System: Power management configured...`, `NVS: Initialized`, `hardware: Foundation initialized`, then remaining layers and Startup release. No simulated settings or test writes in production. ESP-IDF build and target boot are pending. Persistence verification is deferred until a real consumer exists.

Reference: https://docs.espressif.com/projects/esp-idf/en/release-v6.1/esp32s3/api-reference/storage/nvs_flash.html
