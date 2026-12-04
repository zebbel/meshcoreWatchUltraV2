#include "Application.h"
#include "Display.h"

// User-owned application. The framework never automatically wakes the display.
namespace watch_ui::application {
    void init() {
        policy::init();
        // Preserve the current startup behavior. Remove this request to boot dark.
        display::wake();
    }
    void tick() {
        // User screen content belongs here until the screen/timer increments.
        // Preserve the existing EEZ designer values; no invented UI content.
    }
}
