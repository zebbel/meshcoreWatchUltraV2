// Single schema: type, C++ member, INI section, INI key, default, minimum, maximum.
// Included with WATCH_SETTING defined by the structure or the persistence table.
// Keep the original member order for source-compatible aggregate initialization.
WATCH_SETTING(uint32_t, inactivity_ms, "display", "info_timeout_ms", 5000, 1, UINT32_MAX)
WATCH_SETTING(uint32_t, main_timeout_ms, "display", "main_timeout_ms", 10000, 1, UINT32_MAX)
WATCH_SETTING(uint8_t, brightness_percent, "display", "brightness_percent", 40, 0, 100)
WATCH_SETTING(bool, touch_wake, "input", "touch_wake", true, 0, 1)
WATCH_SETTING(bool, wrist_wake, "input", "wrist_wake", true, 0, 1)
WATCH_SETTING(uint8_t, charging_brightness_percent, "display", "charging_brightness_percent", 20, 0, 100)
WATCH_SETTING(uint32_t, double_tap_ms, "input", "double_tap_ms", 300, 1, UINT32_MAX)
WATCH_SETTING(uint32_t, shutdown_confirmation_timeout_ms, "shutdown", "confirmation_timeout_ms", 30000, 1, UINT32_MAX)
