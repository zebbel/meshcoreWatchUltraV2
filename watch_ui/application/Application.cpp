#include "Application.h"
#include "Display.h"

// User-owned application. The framework never automatically wakes the display.
namespace watch_ui::application {
    void init() {
        policy::init();
        // Preserve the current startup behavior. Remove this request to boot dark.
        display::wake();
    }
    bool on_event(const UIEvent &event) {
        // Subscribe to any EventType in init() to receive it here. The default
        // display policy still reconciles mandatory input snapshots, so it
        // does not need duplicate raw-edge subscriptions or extra wake-ups.
        (void)event;
        return false;
    }
    void on_timer(TimerId id) {
        if (policy::on_timer(id)) return;
        // Add other application-owned timer handlers here.
    }
}
