#pragma once

#include "esp_err.h"

namespace hardware::xl9555 {
    // Main-only startup. Critical initialization failure aborts startup.
    void init();

    // Synchronous task-context operations; never call from an ISR.
    esp_err_t set_haptic_enabled(bool enabled);
    esp_err_t set_display_enabled(bool enabled);
    esp_err_t set_touch_reset(bool released);
    // True selects external USB RF; false selects built-in antenna.
    esp_err_t set_lora_antenna(bool external);
    // Reads actual active-low card detect; output unchanged on error.
    esp_err_t is_sd_inserted(bool &inserted);
}
